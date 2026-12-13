# Lab 4: Standalone Audio Player (ESP32-S3, FreeRTOS, ESP-IDF)

**Mindanao State University – Iligan Institute of Technology**
College of Computer Studies · Department of Computer Applications
**BCA152 Microcontrollers** · Section: B186 · December 13, 2026
Instructor: Asst. Prof. Paul Rodolf P. Castor, M.Sc.

## Team

| Member | Role | Main responsibilities |
|---|---|---|
| **Rabbah Alawi** | Project Lead / Firmware Developer | PlatformIO & ESP-IDF setup, pure C firmware (`main.c`), ISR/timer/queue logic, GitHub repository |
| **Gazawe Casim** | Hardware and Testing Engineer | Breadboard wiring, `MP3-TF-16P V3.0` & 5 V power diagnostics, SD card setup, functional testing |
| **Abdul Haq Suba** | System Integration and Documentation | OLED & button verification, playlist preparation, troubleshooting logs, technical report |

---

## Abstract

This project implements a standalone MP3 audio player on an **ESP32-S3-DevKitC-1 N16R8** microcontroller using the **ESP-IDF** framework and **FreeRTOS** in pure C. The system reads user input from three active-low push buttons, drives an **MP3-TF-16P V3.0** (DFPlayer Mini) decoder module over **UART** (`9600` baud) to play MP3 tracks from a FAT32 microSD card, and renders a live user interface on a **0.96" SSD1306 I2C OLED** (`128×64`) using a 1024-byte monochrome framebuffer. Button presses are handled through GPIO falling-edge interrupts, `50 ms` software debouncing, a `350 ms` FreeRTOS one-shot timer for double-click detection, and a FreeRTOS event queue.

---

## 1. Problem and Objectives

Embedded audio devices require deterministic user input handling, reliable serial communication with an external audio decoder, and clear visual feedback without blocking the main control loop.

**Objectives**
1. Interface an **MP3-TF-16P V3.0** audio module and **SSD1306 OLED** display with the ESP32-S3 using native ESP-IDF **UART**, **I2C**, and **GPIO** drivers.
2. Implement interrupt-driven button handling with software debouncing and single-click vs. double-click detection using **FreeRTOS** queues and timers.
3. Render real-time playback status, active control mode, song title, and volume level onto a `128×64` OLED framebuffer.
4. Adapt the reference `ESP32 DevKit (WROOM-32)` design safely to an **ESP32-S3-N16R8** board, verifying electrical and GPIO constraints.
5. Test, troubleshoot, and publish a reproducible ESP-IDF project on GitHub.

---

## 2. Scope and Differences from the Reference Lab

| Item | Reference Lab (`alwyncodes-audio-player`) | This Project | Reason |
|---|---|---|---|
| Microcontroller | ESP32 DevKit (WROOM-32, `esp32dev`) | **ESP32-S3-DevKitC-1 N16R8** (`esp32-s3-devkitc-1`) | Available hardware |
| Source language | C++ (`src/main.cpp` with `extern "C"`) | **Pure C (`src/main.c`)** | Standard ESP-IDF C implementation |
| OLED I2C pins | `GPIO 21` (SDA), `GPIO 22` (SCL) | **`GPIO 8` (SDA), `GPIO 9` (SCL)** | `GPIO 22` does not exist on ESP32-S3 |
| Button GPIOs | `GPIO 32` (Left), `GPIO 33` (Mid), `GPIO 13` (Right) | **`GPIO 4` (Left), `GPIO 5` (Mid), `GPIO 6` (Right)** | `GPIO 26–32` (Flash) and `GPIO 33–37` (Octal PSRAM) are reserved on the N16R8 |
| DFPlayer RX resistor | `1 kΩ` series resistor | **Direct `3.3 V` connection** (tested `10 kΩ` first) | Only `10 kΩ` resistors were available; `10 kΩ` attenuated UART RX on the V3.0 module, while ESP32-S3 outputs safe `3.3 V` TTL |
| DFPlayer track command | `0x03` with remapped `TRACK_MAP[]` | **`0x12` (`/mp3/0001.mp3`–`0004.mp3`)** | Plays tracks directly by `/mp3` filename number without copy-order scrambling |
| Playlist | 6 reference songs | **4 custom songs** (*Weng Weng*, *Closer*, *Diwata*, *Pajama Party*) | Group's custom SD card playlist |

**Framework compliance:** The project uses PlatformIO with `framework = espidf` (ESP-IDF `5.1.1`). No Arduino framework, Arduino libraries, or `setup()`/`loop()` functions are used. The firmware entry point is `void app_main(void)`.

---

## 3. System Overview

```text
 Push Buttons (GPIO 4, 5, 6) ──► GPIO NEGEDGE ISR (50 ms debounce)
                                        │
            ┌───────────────────────────┴───────────────────────────┐
            ▼                                                       ▼
  Left / Right Clicks                                 Middle Click -> 350 ms Timer
            │                                          (Single vs. Double-Click)
            └───────────────────────────┬───────────────────────────┘
                                        ▼
                            FreeRTOS Queue (event_queue)
                                        │
                                        ▼
                               app_main() Event Loop
                       (Playlist / Volume State Machine)
                          │                         │
                          ▼                         ▼
             UART2 (9600 baud, GPIO 17/16)    I2C0 (100 kHz, GPIO 8/9)
                          │                         │
                          ▼                         ▼
               MP3-TF-16P V3.0 + Speaker      SSD1306 OLED (0x3C)
```

**Control Modes** (toggled by **double-clicking** the Middle button):

| Mode | Left Button (`GPIO 4`) | Middle Button (`GPIO 5`) | Right Button (`GPIO 6`) |
|---|---|---|---|
| **PLAYLIST** | Previous track (wraps `1 ↔ 4`, plays immediately) | Play / Pause / Resume | Next track (wraps `1 ↔ 4`, plays immediately) |
| **VOLUME** | Volume down (`-3`, min `0`) | Mute / Unmute (saves & restores volume) | Volume up (`+3`, max `30`) |

---

## 4. Hardware Design

### 4.1 Components

| Qty | Component | Purpose |
|---|---|---|
| 1 | **ESP32-S3-DevKitC-1 N16R8** | Main microcontroller (dual-core LX7, 16 MB Flash, 8 MB Octal PSRAM) |
| 1 | **MP3-TF-16P V3.0** (DFPlayer Mini) | Decodes MP3 files from microSD and drives the speaker |
| 1 | **4 GB microSD card** (FAT32) | Stores `0001.mp3`–`0004.mp3` inside `/mp3` |
| 1 | **2-pin Speaker** | Outputs amplified audio from `SPK1` and `SPK2` |
| 1 | **0.96" SSD1306 OLED** (`GND, VCC, SCL, SDA`) | Displays mode, track title, play state, and volume bar (`0x3C`) |
| 3 | **Tactile push buttons** | Left, Middle, and Right user inputs |
| — | **Breadboard, jumper wires, USB-C data cable** | Prototyping and programming via the `UART` / `COM` port |

### 4.2 Pin Assignment

| Component | Component Pin | ESP32-S3 Pin | Notes |
|---|---|---|---|
| **MP3-TF-16P V3.0** | `VCC` (Pin 1) | **`5V`** (verified 5 V supply) | Amplifier requires stable 5 V power |
| | `RX` (Pin 2) | **`GPIO 17`** (`UART2 TX`) | Direct 3.3 V UART line |
| | `TX` (Pin 3) | **`GPIO 16`** (`UART2 RX`) | Direct 3.3 V UART line |
| | `SPK1` (Pin 6) | Speaker Pin 1 | Bridged output; **never connect to `GND`** |
| | `GND` (Pin 7) | **`GND`** | Common ground |
| | `SPK2` (Pin 8) | Speaker Pin 2 | Bridged output; **never connect to `GND`** |
| **SSD1306 OLED** | `GND` (Pin 1) | **`GND`** | Pin 1 is `GND` on this module |
| | `VCC` (Pin 2) | **`3V3`** | 3.3 V power |
| | `SCL` (Pin 3) | **`GPIO 9`** | I2C0 Clock (`100 kHz`) |
| | `SDA` (Pin 4) | **`GPIO 8`** | I2C0 Data (`100 kHz`) |
| **Left Button** | Switch legs | **`GPIO 4`** to **`GND`** | Internal pull-up enabled |
| **Middle Button** | Switch legs | **`GPIO 5`** to **`GND`** | Internal pull-up enabled |
| **Right Button** | Switch legs | **`GPIO 6`** to **`GND`** | Internal pull-up enabled |

### 4.3 Pin Selection and Electrical Notes
- **Reserved ESP32-S3-N16R8 pins avoided:** `GPIO 26–32` (SPI Flash), `GPIO 33–37` (Octal PSRAM), `GPIO 19–20` (native USB OTG), `GPIO 43–44` (UART0 console/flashing), and strapping pins `GPIO 0, 3, 45, 46`.
- **OLED pin polarity:** This specific OLED module uses **`GND, VCC, SCL, SDA`** ordering (`GND` on Pin 1), powered strictly at `3.3 V`.
- **DFPlayer power finding:** During testing, the `5V` header pin on the initial board did not supply 5 V to the `MP3-TF-16P V3.0`, causing a speaker startup brownout (brief tap sound + single LED flash). Supplying a verified `5V` pin with a shared common `GND` resolved the brownout and produced clear audio.

---

## 5. Firmware Architecture

**Environment:** PlatformIO `espressif32 @ 6.4.0`, ESP-IDF **5.1.1**, board `esp32-s3-devkitc-1`, serial monitor `115200` baud.

### 5.1 Drivers and FreeRTOS Primitives

| Mechanism | Configuration | Responsibility |
|---|---|---|
| **GPIO ISR** (`btn_isr_handler`) | `GPIO_INTR_NEGEDGE`, `GPIO_PULLUP_ENABLE`, `50 ms` debounce via `esp_timer_get_time()` | Detects Left, Middle, and Right presses without polling |
| **Software Timer** (`mid_click_timer`) | One-shot `350 ms` (`xTimerCreate`) | Distinguishes `EV_MID_CLICK` (single) from `EV_MID_DCLICK` (double) |
| **Event Queue** (`event_queue`) | Length `10`, `sizeof(app_event_t)` | Safely passes button events from ISR/timer context to `app_main()` |
| **UART Driver** (`UART_NUM_2`) | `9600` baud, 8N1, `3000 ms` boot delay, `40 ms` inter-command gap | Sends 10-byte DFPlayer packets (`0x7E ... CHK_H CHK_L 0xEF`) |
| **I2C Master** (`I2C_NUM_0`) | `100 kHz`, address `0x3C` | Sends SSD1306 init commands and flushes the `1024`-byte framebuffer |

 ### 5.2 Modules

| File | Purpose |
|---|---|
| `CMakeLists.txt` | Registers all modular C source files with ESP-IDF |
| `main.c` | `app_main()`: creates `event_queue`, initializes modules, runs the event loop |
| `app_config.h` | Pin assignments, UART/I2C settings, debounce/double-click timings, volume defaults |
| `app_types.h` | Shared types (`app_event_t`, `player_state_t`) |
| `oled_ssd1306.c` / `.h` | I2C0 setup, SSD1306 commands, 1024-byte framebuffer, `8×8` font, `oled_draw_ui()` |
| `dfplayer.c` / `.h` | UART2 (`9600` baud) driver and 10-byte packet commands (`play`, `pause`, `resume`, `volume`) |
| `buttons.c` / `.h` | GPIO pull-up inputs, falling-edge ISR (`50 ms` debounce), `350 ms` double-click timer |
| `player.c` / `.h` | Playlist & volume state machine, track list, wrap-around, and mute/unmute logic |

### 5.3 User Interface & Audio Commands
- **Framebuffer (`framebuffer[1024]`):** Renders the mode header (`MODE: [PLAYLIST]` or `MODE: [VOLUME]`), centered track title (`2×` scale if ≤ 8 characters, `1×` otherwise), `Status: Playing` / `Paused`, and a volume progress bar (`0`–`30` or `MUTE`).
- **DFPlayer Commands Used:**
  - `0x06` (`CMD_SET_VOLUME`): Sets volume (`0`–`30`, default `12`).
  - `0x12` (`CMD_PLAY_MP3_FOLDER`): Plays `/mp3/0001.mp3`–`/mp3/0004.mp3`.
  - `0x0E` (`CMD_PAUSE`) / `0x0D` (`CMD_RESUME`): Pauses and resumes the active track.

---

## 6. SD Card Preparation

Format the **4 GB microSD card** as **FAT32**, create a folder named **`/mp3`**, and place the four MP3 files inside:

| File Path | Track Title on OLED |
|---|---|
| `/mp3/0001.mp3` | `Weng Weng` |
| `/mp3/0002.mp3` | `Closer` |
| `/mp3/0003.mp3` | `Diwata` |
| `/mp3/0004.mp3` | `Pajama Party` |

---

## 7. Build and Reproduce

**Requirements:** Visual Studio Code with the PlatformIO IDE extension, Git, an ESP32-S3-DevKitC-1 N16R8 board, and a USB-C data cable.

```ini
; platformio.ini
[env:esp32-s3-devkitc-1]
platform = espressif32 @ 6.4.0
board = esp32-s3-devkitc-1
framework = espidf
monitor_speed = 115200
```

**Steps**
1. Clone the repository into a folder path **with no spaces** (required by ESP-IDF CMake) and open it in VS Code:
   ```powershell
   git clone https://github.com/rabbahalawi/esp32-audio-player.git
   ```
2. Wire the circuit according to Section 4.2 and insert the prepared FAT32 microSD card into the `MP3-TF-16P V3.0`.
3. Plug the USB-C data cable into the **`UART` / `COM`** port on the ESP32-S3-DevKitC-1.
4. Build and upload:
   ```powershell
   pio run -t upload
   ```
   *(If flashing stalls at connecting, hold **BOOT**, tap **RST**, and release **BOOT**.)*
5. Open the serial monitor at `115200` baud:
   ```powershell
   pio device monitor -b 115200
   ```

---

## 8. Test Methodology and Results

| ID | Test | Method | Expected | Result |
|---|---|---|---|---|
| T1 | Boot & OLED initialization | Power on board and wait 3 s | OLED displays `MODE: [PLAYLIST]`, `Weng Weng`, `Status: Paused`, `Vol: 12`; Serial logs ready state | **Pass** |
| T2 | Play / Pause | Single-click Middle button twice in Playlist mode | Track `0001.mp3` plays with audio output, OLED toggles `Playing` ↔ `Paused` | **Pass** |
| T3 | Next / Previous & Wrap-around | Click Right past track 4; click Left past track 1 | Cycles `Weng Weng → Closer → Diwata → Pajama Party → Weng Weng` and plays immediately | **Pass** |
| T4 | Mode switching | Double-click Middle button within `350 ms` | OLED header switches `MODE: [PLAYLIST]` ↔ `MODE: [VOLUME]` | **Pass** |
| T5 | Volume Up / Down | In Volume mode, click Right and Left | Volume changes in steps of `3` (`0`–`30`), audible loudness changes, OLED bar updates | **Pass** |
| T6 | Mute / Unmute | In Volume mode, single-click Middle button | Volume mutes (`MUTE` shown on OLED) and restores previous volume on second click | **Pass** |
| T7 | Instructor Demonstration | Live hardware check of all features | Verified working by course instructor | **Pass** |

---

## 9. Limitations & Troubleshooting Notes

- **Track-end OLED sync:** Because the firmware only transmits UART commands and does not read back `0x3D` (track-finished) notifications from `GPIO 16`, the OLED remains on `Status: Playing` after a track ends naturally unless `dfplayer_rx_task` is added to parse `0x3D`.
- **ESP-IDF path restriction:** The project directory path must not contain whitespace characters.
- **5 V power requirement:** Running the `MP3-TF-16P V3.0` from `3.3 V` or an unpowered `5V` header pin causes amplifier brownouts during playback.

---

## 10. Repository Structure

```text
esp32-audio-player/
├── .gitignore
├── .vscode/
├── CMakeLists.txt
├── platformio.ini
├── sdkconfig.esp32-s3-devkitc-1
├── README.md
└── src/
    ├── CMakeLists.txt
    ├── app_config.h
    ├── app_types.h
    ├── buttons.c
    ├── buttons.h
    ├── dfplayer.c
    ├── dfplayer.h
    ├── main.c
    ├── oled_ssd1306.c
    ├── oled_ssd1306.h
    ├── player.c
    └── player.h
```

---

## 11. References

- Espressif, *ESP-IDF Programming Guide (v5.1)*, https://docs.espressif.com/projects/esp-idf/
- PlatformIO, *Espressif ESP-IDF Framework*, https://docs.platformio.org/en/latest/frameworks/espidf.html
- Reference Repository: `alwyncodes-audio-player` (Lab 4: Audio Player, adapted from *Developing IoT Projects with ESP32*, Ch. 5)
- DFRobot / MP3-TF-16P V3.0 Serial Protocol Reference
- Solomon Systech, *SSD1306 128×64 OLED Driver Datasheet*

*Academic integrity note:* AI tools were used for guidance and code drafting, and all wiring, firmware, and tests were reviewed, executed, and verified by the team.
