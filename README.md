### DeskBuddy

A small voice-activated desk companion built on a **Raspberry Pi Pico W (RP2040)** with a 2.0" ST7789 TFT display, INMP441 I2S microphone, MAX98357A I2S amplifier, and capacitive touch input. It runs an on-device Edge Impulse wake-word model (`"buddy"`), records up to 5 seconds of speech with VAD, and uses Groq (`whisper-large-v3-turbo`, `openai/gpt-oss-120b` with `browser_search`, and `canopylabs/orpheus-v1-english` WAV TTS) over TLS, alongside a three-screen UI (Face, Weather, Alarm/Timer).

#### Setup & Build

1. Edit `DeskBuddy/src/config.h` with your `WIFI_SSID`, `WIFI_PASS`, `GROQ_API_KEY`, and location (`LOC_NAME`, `LOC_LAT`, `LOC_LON`, `TZ_POSIX`).
2. Build and flash with PlatformIO (`rpipicow` environment):
   ```bash
   cd DeskBuddy && pio run
   ```
   Copy `DeskBuddy/.pio/build/rpipicow/firmware.uf2` onto the `RPI-RP2` drive in BOOTSEL mode.

**Pinout:** INMP441 (`SCK=GP10`, `WS=GP11`, `SD=GP12`), MAX98357A (`DIN=GP13`, `BCLK=GP14`, `LRC=GP15`, `GAIN` → `VBUS` for 6 dB), ST7789 BGR (`DC=GP16`, `CS=GP17`, `SCL=GP18`, `SDA=GP19`, `RST=GP20`, `32 MHz` SPI), Touch (`GP22`).

---

### Hardware & Resource Constraints

DeskBuddy runs a wake-word classifier, 5-second voice recorder, HTTPS/TLS client, streaming WAV playback, and a three-screen TFT UI on a **Raspberry Pi Pico W (RP2040)**:

| Resource | Limit | Practical Constraint |
| --- | --- | --- |
| **SRAM** | 256 KB | Shared across CYW43 Wi-Fi/lwIP, BearSSL TLS, TFLite Micro (Edge Impulse), audio buffers, and display sprites. Cannot hold multiple large audio or network buffers at once. |
| **Flash** | 2 MB | Holds the Arduino core, Wi-Fi/TLS stacks, TFT fonts, and the quantized wake-word model (`filesystem_size = 0`; current build uses ~684 KB / 32.7%). |
| **Audio I/O** | Shared I2S / PIO | INMP441 mic and MAX98357A speaker run half-duplex; only one PIO I2S peripheral is active at a time. |
| **Power (`VBUS`)** | 5V / 500–900 mA USB | `VBUS` (Pin 40) powers both the 2.0" ST7789 TFT and MAX98357A. High amp gain causes voltage sag and resets during Wi-Fi TX bursts. |
| **CPU** | 133 MHz Cortex-M0+ | No hardware FPU; BearSSL record decryption (~40 ms) and SPI display pushes compete directly with I2S DMA feeding. |

---

### Memory & Buffer Management

Everything fits in 256 KB SRAM by **time-multiplexing the heap**. Heavy buffers are mutually exclusive—each stage frees its allocation before the next stage begins.

#### Lifecycle Memory Budget

| Stage | Active Allocations | Footprint | What Gets Freed |
| --- | --- | --- | --- |
| **Idle / Wake-Word** | 16 kHz circular mic ring (`16,000 × int16`) + Edge Impulse TFLite arena + 1-bit face sprite (Screen 1 only) | 32 KB ring + 4 KB sprite | Recording buffer, TTS jitter ring, TLS sockets |
| **Recording (VAD)** | 5 s µ-law buffer (`40,000 × uint8`) + 1-bit face sprite | 40 KB + 4 KB | 32 KB wake ring + classifier deinitialized |
| **STT Upload** | 40 KB µ-law buffer + BearSSL (`8 KB RX / 1 KB TX`) + 512 B stack PCM chunk | ~50 KB | Face sprite freed (`FaceEngine::deinit()`) during upload peak |
| **LLM + Web Search** | BearSSL (`16 KB RX / 1 KB TX`) + filtered `ArduinoJson` doc | ~20 KB | 40 KB µ-law buffer freed immediately after STT |
| **TTS Playback** | Transient PCM jitter ring (40 KB) + I2S DMA (`14 × 512` frames) + BearSSL (`16 KB RX / 1 KB TX`) + 4 KB face sprite | ~88 KB | Jitter ring freed and I2S stopped immediately after playback |

#### Key Memory & Streaming Techniques

* **4 KB 1-bit TFT Sprite:** Instead of a full-screen 16-bit framebuffer (153 KB) or an 8-bit sprite (32 KB), the animated face renders into a `200×160` 1-bit `TFT_eSprite` (4,000 bytes) mapped to foreground/background colors via `setBitmapColor()`. The sprite is destroyed when switching to the Weather or Alarm screens.
* **5 Seconds of Audio in 40 KB (G.711 µ-law):** Raw 16-bit PCM for 5 s @ 8 kHz takes 80 KB. Audio is compressed to 8-bit ITU-T G.711 µ-law on capture (40 KB) and expanded back to standard 16-bit WAV on the fly in 512-byte stack chunks while streaming over TLS.
* **Anti-Stutter TTS Pipeline (~1.1 s Cushion):** Combines a transient **40 KB PCM jitter ring** (~853 ms @ 24 kHz, with automatic fallback to 24 KB / 12 KB if fragmented) and a **28 KB I2S DMA buffer** (`14 × 512` stereo frames, ~300 ms). Playback pre-buffers ~680 ms before starting I2S, decimates 48 kHz streams down to 24 kHz, uses non-blocking 25 ms bounded socket reads, and only pushes TFT updates when DMA headroom exceeds 200 ms.
* **Streaming JSON Filtering:** `ArduinoJson` parses Groq responses using `DeserializationOption::Filter` directly from the HTTP stream, discarding `browser_search` tool calls and reasoning metadata without buffering full JSON bodies in RAM.
* **Binary & Heap Hygiene:** Compiled with `-Os -ffunction-sections -fdata-sections -Wl,--gc-sections`. If Edge Impulse ever reports `EI_IMPULSE_OUT_OF_MEMORY`, the wake-word callback switches to a low-RAM mode that frees the 32 KB audio buffer on the final DSP window before the neural net runs.

---

### Difficulties & Resolutions

#### Hardware, Power & Audio

* **Silent speaker & USB brownouts on shared `VBUS`:** MAX98357A initially had no power on `VIN`, and running it at default 9–12 dB gain on USB power risks brownouts when audio peaks overlap Wi-Fi TX.
  * *Fix:* Wired a shared 5V `VBUS` node (`Pin 40` → TFT `VCC`, MAX98357A `VIN`, and `GAIN` to lock **6 dB** hardware gain). Compensated in software with a `+6.8 dB` (`560/256`) gain stage feeding a soft-knee limiter (`22,000` knee, `31,500` ceiling) for clear speech without clipping or resets.
* **Audio breaking up & cut-off chimes:** Blocking TLS reads (~40 ms per record) and 20 MHz SPI draws starved the I2S FIFO; stopping I2S immediately after writing samples discarded audio still sitting in DMA.
  * *Fix:* Added the 40 KB jitter ring + 28 KB DMA cushion, 680 ms pre-buffering, non-blocking socket polling, 32 MHz SPI, 8–12 ms fade-in/out ramps, and `drainAndStopSpeaker()` (writes trailing silence + `i2sOut.flush()` before `end()`).

#### Wake-Word & Microphone Capture

* **"Buddy" wake-word missed or chopped:** Switching to Face/Alarm screens previously turned off ML, and stop-and-go 1-second capture left a 718 ms inference blind gap that sliced the wake word in half.
  * *Fix:* Kept wake-word running across all 3 screens via a continuous 16 ms (256-sample) circular ring buffer with RMS onset gating (`WAKE_RMS_GATE = 120.0f`, classifying ~450 ms after speech onset). `>= 80%` wakes immediately (`EI_REPEAT_HITS_WAKE = 1`), with an optional repeat-ripple helper if raised to `2`.
* **Rejected speech & Whisper `"Thank you."` hallucinations:** INMP441 output shifted by `>> 14` was too quiet at desk distance (~-55 dBFS), startup DC transients + wake-chime echo inflated the VAD noise floor, and quiet clips made Whisper hallucinate `"Thank you."` or drift out of English.
  * *Fix:* Raised mic gain (`>> 13` wake, `>> 12` recording), pre-converged the DC blocker and locked the active L/R channel during warmup, added a 130 ms post-chime echo delay, retained calibration chunks so the first word isn't clipped, normalized clips up to `-2.7 dBFS` during upload, locked `language=en` + `temperature=0`, and filtered low-RMS hallucinations.
  * 
#### Cloud API & Billing Constraints

* **API rejections across providers (`400`, `402`) and TTS limits:** Gemini failed on a missing JSON bracket and paid-only `google_search` / `$0` prepay billing locks (`HTTP 402`); Mistral returned `HTTP 402` (`2314`) without an activated workspace subscription; Groq's Orpheus TTS required one-time console terms acceptance (`HTTP 400`) and enforces a 200-character per-request limit.
  * *Fix:* Standardized on Groq's free no-card stack (`whisper-large-v3-turbo` → `openai/gpt-oss-120b` with `browser_search` + automatic fallback → `canopylabs/orpheus-v1-english` WAV). Added sentence-aware `<= 195`-char chunking, dynamic WAV `fmt`/`data` header parsing, ASCII sanitization, and exact HTTP error reporting on the TFT header.
#### Display & Firmware Toolchain

* **Blueish display tint (orange rendered as cyan):** The `GMT020-03-SD` ST7789 panel uses BGR subpixel order, swapping red and blue channels.
  * *Fix:* Added `-DTFT_RGB_ORDER=TFT_BGR` to `build_flags`.
* **Weather screen showed only `"C"` with blank numbers:** `arduino-pico` links `newlib-nano`, which omits `%f` support in `snprintf`.
  * *Fix:* Replaced float `printf` calls with an integer-tenths formatter (`fmtTenths`) and drew a double-ring degree symbol.
* **Compiler errors on `arduino-pico` / GCC 16:** `Stream::readBytes()` is non-virtual in `ArduinoCore-API` (failing `override`), and Edge Impulse headers missed explicit `<cstdint>` includes under GCC 16.
  * *Fix:* Dropped `override` on `HttpBodyStream::readBytes` and force-included `include/ei_gcc16_fix.h`.


