# ESP32-CAM UART Data Logger

**Firmware version:** `v0.3.2`  
**Target board:** AI-Thinker ESP32-CAM (classic ESP32, with PSRAM)  
**Build system:** PlatformIO / Arduino-ESP32  
**Primary use:** Continuous capture of the DC200 tracker UART log during bench and in-vehicle testing.

## 1. Purpose

This project turns an ESP32-CAM into an independent UART data logger. It was built to support debugging and field investigation of the DC200 tracker, especially problems that are intermittent or difficult to reproduce when the tracker is installed in a vehicle.

The logger captures the tracker's UART output continuously and stores the original received bytes on a microSD card. The same incoming data can also be mirrored to a computer over a USB-to-TTL adapter for live viewing. This makes it possible to review the firmware's reported state, GNSS information, modem responses, AT command sequences, network events, and the timing of events before and after a problem occurs.

The logger records the tracker's UART output; it does **not** directly measure the GNSS antenna signal or passively capture every internal modem interface.

## 2. Current firmware behavior

The settings below describe the current source in `v0.3.2` (`include/config.h` and `src/main.cpp`). They supersede older README notes where values differ.

| Item | Current behavior |
|---|---|
| UART | UART0, 115200 baud, 8 data bits, no parity, 1 stop bit (8N1) |
| UART flow control | Disabled |
| Tracker input | GPIO3 / U0R (tracker TX to logger RX) |
| PC monitor output | GPIO1 / U0T (logger TX to USB-TTL RX) |
| SD interface | `SD_MMC`, 1-bit mode |
| SD clock | 10 MHz |
| Log file interval | 60 seconds, measured from the first received block of the session |
| File synchronization | Approximately every 5 seconds while data is being received |
| New session | Created when the gap between received data exceeds 60 seconds; exactly 60 seconds does not start a new session |
| UART RX buffer | 16 KiB |
| PSRAM queue | Up to 3 MiB, while reserving at least 512 KiB of PSRAM for other use |
| Maximum log-file payload | 1 MiB per file |
| Reserved card space | 2 MiB; the logger stops before consuming this reserve |
| PC mirroring | Enabled; best effort and lower priority than SD capture |
| Camera / Wi-Fi / Bluetooth | Not initialized |

The 60-second session-gap value is the current value in `include/config.h` (`SESSION_GAP_MS = 60000`). Do not use the older 120-second value found in previous documentation when describing this firmware build.

## 3. Hardware and wiring

Use a classic AI-Thinker ESP32-CAM board with working PSRAM and a FAT32-formatted microSD card.

### 3.1 Tracker and computer connections

| Source | Destination | Notes |
|---|---|---|
| Tracker UART TX (GPIO43 on the G500 tracker) | ESP32-CAM U0R / GPIO3 | 3.3 V UART logic; logger receives tracker output |
| Tracker GND | ESP32-CAM GND | Common ground is required |
| ESP32-CAM U0T / GPIO1 | USB-to-TTL adapter RX | Sends the live log to the computer |
| USB-to-TTL adapter GND | ESP32-CAM GND | Common ground |
| Stable 5 V supply | ESP32-CAM 5V pin | Do not connect vehicle 12 V directly or power the board through its 3.3 V pin |

**Important:** During normal logging, disconnect the USB-to-TTL adapter's TX wire from GPIO3. The tracker TX and adapter TX must never drive the same RX pin at the same time. The adapter is used as an output monitor in normal operation. For programming, disconnect the tracker TX first and temporarily connect adapter TX to GPIO3 as required by the board's upload procedure.

The UART input is GPIO3, not GPIO13. Do not reuse SD or other board signals for UART wiring.

### 3.2 microSD connections

The on-board microSD slot is used through `SD_MMC` in 1-bit mode:

| SD signal | ESP32-CAM GPIO |
|---|---:|
| CLK | GPIO14 |
| CMD | GPIO15 |
| D0 | GPIO2 |

GPIO13 is not used as the UART input in this build. Insert or remove the microSD card only while the logger is powered off.

### 3.3 Status LED

The current firmware uses one blue status LED output on **GPIO33**, active-low. The external LED connection uses a series resistor (for example, 330 Ω) from 3.3 V to the LED anode, with the LED cathode connected to GPIO33. GPIO33 is generally not available on the standard ESP32-CAM header and may require access to the appropriate board pad. Verify the pad against the exact board revision before soldering.

GPIO4 is driven low by the firmware to keep the on-board flash LED off. The older GPIO0 LED wiring is not used by this version.

## 4. Status LED indications

The LED state is managed by a separate task, so the blink timing does not intentionally block UART reception or SD writes.

| Logger state | Blue LED behavior |
|---|---|
| From the start of `setup()` until initialization completes | Steady ON |
| Ready and waiting for tracker data | Slow blink: 500 ms ON / 500 ms OFF |
| Data received, but a successful save/sync for the current receive period has not yet been confirmed | Slow blink: 500 ms ON / 500 ms OFF |
| Data received and a save/sync covering the latest received data has been confirmed | Fast blink: 125 ms ON / 125 ms OFF |
| No UART data for at least 5 seconds but less than the 60-second session gap | Steady ON |
| No UART data for 60 seconds or more | Slow blink: 500 ms ON / 500 ms OFF |
| Fatal logger fault or latched quality warning | OFF until reset |

The silence threshold is `LED_SILENCE_MS = 5000`; the session-gap threshold is `SESSION_GAP_MS = 60000`. When data resumes, the LED returns to slow blink until a successful save/sync covering the new data is confirmed, then changes to fast blink.

A warning can turn the LED off without necessarily stopping SD recording. Examples include UART overflow/frame/parity events or bytes that could not be mirrored to the PC. A fatal storage or queue fault can stop logging. Use the `[LOGGER]` messages and the information file to identify the actual cause; the LED alone does not distinguish every fault.

## 5. Data capture and storage

### 5.1 Capture pipeline

UART reception runs independently from SD writing:

1. UART0 receives the tracker's original byte stream.
2. The RX task timestamps each received block using the logger's monotonic clock and places it in a PSRAM-backed queue.
3. The RX task looks for the tracker's GPS time line to maintain an approximate wall-clock timestamp for file naming.
4. If PC mirroring is enabled, the same received bytes are queued for best-effort output on UART0 TX.
5. The main loop writes queued blocks to the SD card, synchronizes the active file periodically, and rotates files at the configured interval.

The logger stores the original UART bytes. It does not intentionally remove ANSI sequences, convert line endings, or rewrite the tracker log text. File boundaries are based on received blocks, not complete text lines, so a long line can be split between adjacent files.

### 5.2 File rotation and session numbering

A new log file is opened when the first data block for a session arrives. Subsequent files are rotated in 60-second windows measured with the logger's monotonic clock. Empty intervals do not create empty files.

A new session starts only when the interval between received data blocks is **greater than 60 seconds**. Exactly 60 seconds remains in the current session. Each session starts file numbering at `0001`. A reboot of the logger also creates a new session. On boot, the logger scans the existing `/logs` directory and continues with a session number above the highest session number found; existing files are not automatically deleted.

Example names:

```text
/logs/1-0001-time_05-08-13_15-50-15.txt
/logs/1-0002-time_05-08-13_15-51-15.txt
/logs/2-0001-time_05-08-16_12-47-28.txt
```

The filename structure is:

```text
<session>-<file-number>-time_<YY-MM-DD_HH-MM-SS>.txt
```

### 5.3 Open and completed files

While a file is being written, it has the `.open.txt` suffix:

```text
/logs/1-0003-time_05-08-13_15-52-15.open.txt
```

After a successful flush/sync and close, it is renamed to the completed `.txt` form. A file that remains `.open.txt` indicates that successful completion was not confirmed. The logger does not overwrite or automatically delete such files; inspect them as potentially incomplete data.

### 5.4 Time source and filename timestamps

The logger extracts GPS epoch time from tracker lines matching this pattern:

```text
[SYS]-Time: GPS: 1793794815, NTP:1793794814
```

The GPS epoch value is converted to the Solar Hijri calendar and Tehran time using a fixed UTC+03:30 offset. Filenames use the `YY-MM-DD_HH-MM-SS` form; for example, `05` is Solar Hijri year 1405.

The timestamp is used to label the file's estimated start time. File-window boundaries themselves use the logger's monotonic clock, so a change in the received GPS time does not change the 60-second rotation interval.

A timestamp of zero or one outside the supported 2020–2099 range is rejected. If no valid time has been received, the file is named with `time_UNKNOWN`. If a valid time arrives before that open file is finalized, the logger can calculate and apply the estimated start time when naming the completed file. Previously completed `UNKNOWN` files are not renamed later.

The logger has no independent battery-backed RTC. After a logger reboot, it must receive a valid time from the tracker again. It does not independently verify that the tracker's GPS time is correct.

## 6. Information and diagnostic file

The logger maintains a small key-value information file on the SD card:

```text
/log-file-infirmation.txt
/log-file-infirmation.tmp
/log-file-infirmation.bak
```

The filename spelling `infirmation` is intentional in the current firmware source; use that exact name when looking for the file.

The file contains information such as:

- Number of completed and incomplete log files.
- Total bytes written to log files.
- Card and filesystem capacity, used space, and free space at the last update.
- Last session and file number.
- Last file name and state (`OPEN` or completed).
- Logger state and last I/O error code.
- UART overflow events and UART frame/parity errors since boot.
- Software-dropped bytes and PC-monitor-dropped bytes since boot.
- Calendar and timezone configuration.

The information file is updated when a file is created or closed and after important errors, not every five seconds. It is written through a temporary file and synchronized before replacing the main file; a backup copy is retained. This reduces risk but is not a transactional guarantee against power loss. Counts are rebuilt from the SD directory on each boot if needed. Error counters are for the current boot and are not a permanent event history.

## 7. Buffering, synchronization, and fault handling

- The UART driver's RX buffer is configured to 16 KiB.
- Received data is queued in PSRAM using blocks of up to 256 payload bytes plus block metadata.
- The queue allocation is capped at 3 MiB and leaves at least 512 KiB of PSRAM unallocated. The actual allocation is printed during boot.
- The logger requires PSRAM and at least 512 KiB of safely allocatable queue memory. It does not start capture if this requirement is not met.
- The SD file is flushed and `fsync` is requested approximately every five seconds while data is being processed. Actual timing depends on the SD card and filesystem response.
- The per-file payload budget is 1 MiB. The logger also reserves 2 MiB of card space and does not automatically format the card.

The following conditions can stop SD capture until the logger is reset and the underlying issue is corrected:

| State / error | Meaning |
|---|---|
| `SD_FULL` | Not enough free space to safely start the next file; existing files are retained |
| `BUFFER_FULL` | The SD writer could not keep up and the PSRAM queue filled; queued old blocks are not silently overwritten |
| `SD_OPEN_ERROR` / `SD_WRITE_ERROR` | File could not be opened or data could not be written reliably |
| `SD_SYNC_ERROR` | Flush or `fsync` failed |
| `SD_RENAME_ERROR` | Final rename of a completed file failed |
| `INFO_WRITE_ERROR` | The information file could not be updated reliably |
| Boot/mount/PSRAM errors | Logger does not announce READY and capture does not start |

After a capture fault, PC mirroring may continue on a best-effort basis, but further SD storage is not guaranteed. The logger does not automatically delete old files, hot-swap the SD card, or guarantee recovery from a card failure.

The five-second sync interval reduces the amount of data at risk but does not guarantee that only five seconds can be lost during sudden power removal. Data may also be in UART hardware buffers, the PSRAM queue, stdio buffers, the SD controller, or the card's internal cache. A power interruption can also damage FAT filesystem metadata.

## 8. Build and upload

### Requirements

- Visual Studio Code with the PlatformIO extension, or PlatformIO Core.
- ESP32-CAM AI-Thinker board with PSRAM.
- USB-to-TTL adapter with 3.3 V UART logic.

The project pins `platform-espressif32` to version `6.9.0` and uses the Arduino framework.

### Build

Open the project directory containing `platformio.ini`, then run:

```bash
pio run -e esp32cam
```

### Upload

1. Power off the logger.
2. Disconnect the tracker's TX wire from GPIO3.
3. Connect the USB-to-TTL adapter TX to GPIO3 and adapter RX as required for serial monitoring/programming.
4. Connect GPIO0 to GND for the ESP32-CAM programming boot mode.
5. Power the board and upload:

```bash
pio run -e esp32cam -t upload --upload-port /dev/ttyUSB0
```

Replace `/dev/ttyUSB0` with the actual serial port on the host computer. On Windows, use the corresponding `COM` port.

6. Power off the board, remove the GPIO0-to-GND connection, and disconnect adapter TX from GPIO3.
7. Reconnect tracker TX to GPIO3 and keep adapter RX connected to GPIO1 if live PC monitoring is required.
8. Insert the microSD card while the logger is powered off, then power it on.

Uploading replaces the logger firmware but does not format or erase the microSD card.

## 9. Normal startup and operation

1. Prepare a FAT32 microSD card and insert it while the logger is powered off.
2. Connect tracker TX, common ground, stable 5 V power, and (optionally) the USB-to-TTL monitor connection as described above.
3. Open the computer's serial terminal at `115200 baud, 8N1`, with flow control and local echo disabled.
4. Power on the logger. It initializes UART, checks PSRAM, mounts the SD card, scans existing logs, and prepares the optional PC monitor.
5. Wait for:

```text
[LOGGER] READY - start/restart tracker now.
```

6. Start or restart the tracker only after the READY message. Data sent before READY is not part of the guaranteed capture.
7. Confirm that the blue LED changes from its startup indication and that new files appear under `/logs`.

To remove the SD card, stop the tracker from transmitting and allow the active file to close. The file window is 60 seconds; wait until the active `.open.txt` file has been finalized, then power off the logger before removing the card. Do not remove the card while the logger is powered.

## 10. Reviewing a capture

- Copy the `/logs` directory and `log-file-infirmation.txt` from the SD card to the computer.
- Sort log files by session number and file number to reconstruct the capture order.
- Join adjacent files carefully if a complete continuous text stream is required; a line can cross a file boundary because rotation occurs on receive-block timing.
- Check for `.open.txt` files before treating a session as complete.
- Review the information file for UART overflow, UART errors, software-dropped bytes, and monitor-dropped bytes.
- Use the SD files as the primary record. The live PC monitor is best effort and can drop bytes independently of SD capture.

The supplied sample SD capture demonstrates the current naming convention, minute-based files, session numbering, and the information file. It is an example of logger output, not a guarantee that every future capture will have the same number of files or the same tracker content.

## 11. Limitations and test status

- This logger records the tracker's UART output; it does not measure RF signal strength at the antenna connector or decode private internal modem buses.
- There is no hardware flow control or retransmission protocol between tracker and logger. Exact loss accounting for every possible UART hardware overrun is not guaranteed.
- PC mirroring is best effort. A monitor drop does not necessarily mean the SD copy also dropped the same bytes.
- `fsync` every five seconds is not a hard power-loss guarantee.
- The card must be FAT32 and must be healthy. The firmware does not automatically format it.
- The logger does not support safe live SD-card removal/insertion.
- Large numbers of minute-based files can increase boot-time directory scanning.
- The Solar Hijri filename conversion and timestamp parser are designed for the supported epoch range stated above; the logger does not independently validate the tracker's time source.

The project includes local logic/status tests and a PlatformIO build configuration. Hardware validation should still be performed on the actual ESP32-CAM, SD card, power supply, and tracker wiring before relying on a capture for a critical investigation.

## 12. Project layout

```text
esp32cam-Data-logger/
├── include/
│   ├── config.h          # UART, SD, buffering, timing, and LED configuration
│   ├── file_open.h       # Exclusive log-file creation helper
│   ├── logic.h           # Timestamp parsing and file/session timing logic
│   ├── status_led.h      # Status LED interface
│   └── status_logic.h    # LED state machine
├── src/
│   ├── main.cpp          # UART capture, buffering, SD writing, metadata
│   └── status_led.cpp    # GPIO33 status LED task
├── tests/
│   ├── test_file_open.cpp
│   ├── test_logic.cpp
│   └── test_status.cpp
├── platformio.ini
├── LED_GUIDE.md
├── VALIDATION.md
└── README.md
```

## 13. Useful source references

- `include/config.h` — current hardware pins, baud rate, timing, buffer limits, and LED configuration.
- `src/main.cpp` — startup sequence, UART RX task, PSRAM queue, SD file rotation, sync, metadata, and error handling.
- `include/logic.h` — GPS timestamp parsing, Solar Hijri conversion, session-gap and file-window calculations.
- `include/status_logic.h` and `src/status_led.cpp` — status LED state machine and GPIO33 implementation.
- `LED_GUIDE.md` — additional LED wiring and behavior notes. If any timing differs, use `include/config.h` and the compiled source as the authority for the current build.
- `VALIDATION.md` — development checks and hardware test checklist.

## 14. References

- [Arduino-ESP32 SD_MMC API](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/sdmmc.html)
- [ESP-IDF UART API](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/uart.html)
- [ESP-IDF external RAM / PSRAM](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/external-ram.html)
