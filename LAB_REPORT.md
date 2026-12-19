# ESP32 SPIFFS Audio Player Laboratory Report

**Student Name:** [Student Name]  
**Student ID:** [Student ID]  
**Course / Subject:** [Course / Subject]  
**Section:** [Section]  
**Instructor Name:** [Instructor Name]  
**Date:** December 19, 2026

## Abstract

This report documents an ESP32 audio player that reads MP3 files from a SPIFFS partition, decodes them with the managed esp-audio-player component, and sends PCM data to an I2S amplifier. A 128 × 64 SSD1306 OLED displays the selected title and playback state, a volume bar and percentage, and a user-mute badge. Four active-low buttons handle navigation, playback, volume, and mute.

The repository currently contains four 45-second, 64 kbps mono clips and four PNG files. The active audio and image entries are joined through <code>spiffs/info.json</code>. The source confirms the I2S and GPIO mappings, track-switching flow, callback-based state tracking, and separate user/player mute flags. No serial log, hardware photo, or live playback result was present during this repository inspection. Runtime behavior is therefore marked separately from source-level checks.

## Objectives

1. Describe the firmware architecture and verify its pin and partition mappings from the repository.
2. Record the current audio asset migration and SPIFFS byte totals.
3. Explain playback, volume scaling, track switching, user mute, and OLED behavior.
4. Separate source and build-artifact evidence from hardware test results.
5. Identify details that require a live board or historical build records.

## System architecture and setup

The firmware starts in <code>main/audio_player.cpp</code>. It mounts the partition named <code>storage</code> at <code>/spiffs</code>, initializes the button scanner, initializes I2S and the managed audio player, then creates the OLED UI and its event tasks. <code>AppNav</code> parses <code>/spiffs/info.json</code> into records containing a display title, audio filename, and image filename. The UI constructs an audio path from the selected filename and asks <code>AppAudio</code> to play it.

The audio player decodes MP3 data to PCM and calls the application I2S write and clock callbacks. The button scanner sends debounced events through a FreeRTOS queue. The audio callback sends playback-state events through a separate queue. The UI refreshes its OLED after button, volume, mute, and audio-state changes.

### Hardware bill of materials

| Component | Requirement or verification limit |
| --- | --- |
| ESP32 development board | Firmware target is <code>esp32</code>. The exact board SKU is not specified |
| SSD1306 OLED | 128 × 64, I2C address 0x3C |
| MAX98357A I2S amplifier | Expected amplifier for the requested hardware setup. No SD_MODE GPIO is configured |
| Speaker | Use a speaker supported by the actual amplifier breakout. The repository does not state impedance or power rating |
| Four momentary push buttons | Each input is active-low and configured with an internal pull-up |
| USB supply and wiring | Required for the physical setup. Exact power supply, board revision, and wire lengths are not recorded |

### Pin connection table

The pin numbers below are verified in source. Actual continuity and board wiring were not available for inspection.

| ESP32 pin | Firmware signal | Connection |
| ---: | --- | --- |
| GPIO 21 | I2C SDA | SSD1306 SDA |
| GPIO 22 | I2C SCL | SSD1306 SCL |
| GPIO 25 | I2S WS/LRC | MAX98357A LRC |
| GPIO 26 | I2S BCLK | MAX98357A BCLK |
| GPIO 27 | I2S TX data | MAX98357A DIN |
| GPIO 32 | Previous track / volume down | Button to ground |
| GPIO 33 | Play/Pause / view and volume-mode mute click | Button to ground |
| GPIO 14 | Next track / volume up | Button to ground |
| GPIO 23 | Dedicated user mute | Button to ground |

The MAX98357A SD_MODE input has no ESP32 GPIO mapping in the source. The firmware uses software mute. Its physical connection or resistor strap is not recorded.

<code>AppUi.hpp</code> configures I2C controller 0 at 400 kHz and uses address 0x3C. <code>AppAudio.hpp</code> configures I2S controller 0 as master transmit. The configured button GPIOs use internal pull-ups, with GPIO edges sampled every 10 ms and accepted after 40 ms of stability.

The firmware does not assign a GPIO to the MAX98357A SD_MODE input. Software mute sets I2S output samples to zero. The MAX98357A datasheet describes SD_MODE low as shutdown and describes resistor-selected left, right, or a left/right mono mix of (left/2 + right/2). Whether a breakout leaves SD_MODE unconnected or straps it through a resistor must be checked on the actual hardware. The firmware does not itself perform the stereo-to-mono average. See the [Analog Devices MAX98357A/MAX98357B datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX98357A-MAX98357B.pdf).

## Methodology and implementation

### Firmware configuration and SPIFFS packaging

The root <code>CMakeLists.txt</code> includes the ESP-IDF project build system. <code>main/CMakeLists.txt</code> registers <code>audio_player.cpp</code> and packages <code>../spiffs</code> as the partition image named <code>storage</code> with <code>FLASH_IN_PROJECT</code>. The checked-in SDK configuration selects ESP-IDF target <code>esp32</code>, a custom partition table, a 4 MiB flash size, and a partition-table offset of 0x8000.

The active partition map is:

| Partition | Type | Offset | Size |
| --- | --- | ---: | ---: |
| nvs | data / nvs | 0x9000 | 0x6000 |
| phy_init | data / phy | 0xF000 | 0x1000 |
| factory | app / factory | 0x10000 | 1 MiB |
| storage | data / spiffs | 0x110000 | 2 MiB |

The storage offset is blank in the CSV, so ESP-IDF places it after the factory app at the next valid alignment. The generated partition binary confirms 0x110000. SPIFFS has 2,097,152 raw bytes. The local <code>build/storage.bin</code> is 2,097,152 bytes, matching the partition image size. The binary size is not the amount available for user files because SPIFFS reserves space for filesystem structures and allocation.

<code>main/audio_player.cpp</code> uses mount point <code>/spiffs</code>, label <code>storage</code>, a maximum of ten open files, and <code>format_if_mount_failed = false</code>. It does not log a runtime used/free-space reading. ESP-IDF’s SPIFFS guide warns that only around 75% of assigned space is reliably usable. On a 2 MiB partition this guideline is 1,572,864 bytes. The current file payload is 1,588,052 bytes, about 75.7% of raw capacity and 15,188 bytes above that approximate guideline before filesystem overhead. The source sum fits below the raw partition boundary, but free space on the actual device remains unverified. See the [ESP-IDF SPIFFS guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/spiffs.html).

### Audio engine, I2S, and navigation

<code>AppAudio.hpp</code> creates an I2S channel on controller 0 in master mode. Initial settings are 44.1 kHz, 16-bit stereo, eight DMA descriptors, 512 frames per DMA descriptor, and automatic clearing. The player callback configuration uses priority 1 on core 0. The installed audio player enables its stereo-output option in the legacy API.

<code>i2s_write_cb</code> accepts PCM in chunks of at most 2,048 16-bit samples, applies the user/player mute and saved-volume settings, then writes with <code>i2s_channel_write</code>. It ignores the player-supplied timeout argument and uses a fixed 1,000 ms timeout. <code>i2s_clk_cb</code> validates rates, 16/24/32-bit widths, and mono/stereo modes, then disables the I2S channel, reconfigures clock and slot format, and attempts to enable the channel again. <code>i2s_mute_cb</code> records the audio player’s internal mute setting.

The expression used for sample scaling is effectively:

    scaled_sample = input_sample × saved_volume / 100

On the ESP32 target, the signed 16-bit input promotes to 32-bit <code>int</code> before multiplication. At maximum volume, the largest intermediate magnitude is 3,276,800, so it remains within signed 32-bit range. The result is then scaled back into the <code>int16_t</code> output range. The volume steps linearly in amplitude. Half amplitude is about -6.0 dB relative to full-scale amplitude, while perceived loudness is not linear.

<code>m_user_muted</code> records the button-controlled state. <code>m_player_muted</code> records internal mute calls from the audio library. Track transitions can change the latter without changing the OLED’s user-mute indicator. <code>toggleUserMute()</code> returns the new boolean state and prints <code>Mute: ON</code> or <code>Mute: OFF</code>. <code>isUserMuted()</code> supplies the display state. <code>getSavedVolume()</code> returns the 0–100 volume setting even when muted. The setting defaults to 50 and remains in RAM because the application does not call NVS to save it.

For track switching, <code>AppAudio</code> stores <code>m_current_file</code>. When a different filename is requested, it sends the installed player’s stop request before opening the new file and queuing playback. Busy player requests are retried briefly. Audio state is synchronized from the player callback instead of an expected-state array. <code>AppUi</code> calls this path after Next or Prev when playback is active or pending. The previous source version is not present, so the original failure sequence cannot be reconstructed from a diff.

### OLED and controls

<code>AppUi</code> clears and redraws the 128 × 64 display. The volume bar uses <code>ssd1306_fill_rectangle</code> and <code>ssd1306_draw_line</code>, APIs declared in the installed driver header. It draws within the bottom 10 rows and shows the saved percentage at the bottom right. The top-right MUTE text depends only on <code>isUserMuted()</code>. The driver does not need an inversion mode for the current text badge.

The track record stores an image filename, and <code>info.json</code> maps the active clips to <code>dog.png</code>, <code>donkey.png</code>, <code>goose.png</code>, and <code>sheep.png</code>. The current <code>AppUi</code> never reads the image member or loads PNG data, so artwork is mapped but is not rendered on the OLED.

| Button input | Playlist view | Volume view |
| --- | --- | --- |
| GPIO 33, single click | Play or pause | Toggle user mute |
| GPIO 33, double click | Switch view | Switch view |
| GPIO 32, debounced release | Previous track | Reduce volume by 10 |
| GPIO 14, debounced release | Next track | Raise volume by 10 |
| GPIO 23, debounced click | Toggle user mute | Toggle user mute |

The center button uses a 350 ms double-click window. The dedicated mute event is sent after a stable press and release, so one physical click yields one toggle.

### Custom audio migration and storage optimization

The repository contains the earlier dog, donkey, goose, and sheep files under <code>spiffs_backup/</code>. The current source clips are in <code>new_audio/</code>, and the active trimmed clips are in <code>spiffs/</code>. Frame-header analysis of the staged MP3 files found 128 kbps, 48 kHz joint-stereo streams. Durations below are derived from MPEG Layer III frame counts, not from a recorded FFmpeg log.

| Source clip | Source bytes | Frame-derived duration | Active output name |
| --- | ---: | ---: | --- |
| Chipi Chipi | 2,165,906 | 135.36 s | chipi_chipi.mp3 |
| Low Cortisol | 1,168,657 | 73.03 s | low_cortisol.mp3 |
| Terranova | 2,092,186 | 130.75 s | terranova.mp3 |
| Tiktok Mix | 1,371,012 | 85.68 s | tiktok_mix.mp3 |
| **Total staged source** | **6,797,761** | **424.82 s, about 7:04.8** | — |

The current output files are MPEG-1 Layer III, 44.1 kHz, 64 kbps, mono. Each is 360,280 bytes and contains about 45.035 seconds by frame count. The four outputs total 1,441,120 bytes. Including the four PNG files and <code>info.json</code>, the current <code>spiffs/</code> file payload is 1,588,052 bytes.

| Conversion case | Approximate audio bytes | Interpretation |
| --- | ---: | --- |
| Staged source clips | 6,797,761 B | About 6.483 MiB and 7:04.8 total |
| Full-length 64 kbps mono estimate | About 3,398,592 B bitrate payload | Derived from total frame duration. The supplied migration note gave a rounded estimate of about 3.38 MB. Either estimate exceeds a 2 MiB partition before images and filesystem overhead |
| Four 45 s, 64 kbps mono outputs | 1,441,120 B actual | 360,280 B per current file, about 351.8 KiB each |
| Current full <code>spiffs/</code> payload | 1,588,052 B actual | About 1.514 MiB including 146,491 B of PNGs and 441 B of JSON |

The requested normalization recipe is <code>loudnorm=I=-14:TP=-1.5:LRA=11</code>, with 44.1 kHz, 64 kbps, mono, metadata removal, ID3v2 disabled, Xing header disabled, and a 45-second output limit. No conversion command history is checked in, and no FFmpeg executable was found on the inspected PATH. The following is therefore a reproducible command, not a verified historical command or command run:

    ffmpeg -i "input.mp3" -map_metadata -1 -af "loudnorm=I=-14:TP=-1.5:LRA=11" -ar 44100 -ac 1 -c:a libmp3lame -b:a 64k -id3v2_version 0 -write_xing 0 -t 45 "spiffs/output.mp3"

The active JSON entries preserve the prior icon files:

| Display title | Audio file | PNG mapping |
| --- | --- | --- |
| Chipi Chipi | chipi_chipi.mp3 | dog.png |
| Low Cortisol | low_cortisol.mp3 | donkey.png |
| Terranova | terranova.mp3 | goose.png |
| Tiktok Mix | tiktok_mix.mp3 | sheep.png |

The earlier playlist in <code>spiffs_backup/info.json</code> maps the original animal titles to matching audio and PNG names:

| Earlier title | Backup audio | Backup PNG | Audio bytes |
| --- | --- | --- | ---: |
| Dog | dog.mp3 | dog.png | 62,693 |
| Donkey | donkey.mp3 | donkey.png | 275,479 |
| Goose | goose.mp3 | goose.png | 176,840 |
| Sheep | sheep.mp3 | sheep.png | 137,552 |

### Debugging, problems, and solutions

| Issue or change | Current repository evidence | Historical verification |
| --- | --- | --- |
| Silent dog clip | <code>spiffs_backup/dog.mp3</code> exists. Current active playlist uses the four custom clips. The supplied project notes describe loudness normalization and removal of ID3v2/Xing headers | No before/after audio, old firmware, or FFmpeg log is included, so the original cause and fix are not independently demonstrated |
| Track-switching stalls or skips | Current <code>AppAudio</code> tracks <code>m_current_file</code>, stops before opening a different file, retries busy requests, and updates state through player callbacks. Buttons debounce for 40 ms | Current code can be inspected. No pre-fix diff or on-board rapid-switch log is present |
| Player mute changes OLED badge | Separate <code>m_user_muted</code> and <code>m_player_muted</code> fields keep player transition calls away from the user-mute display state | Current source confirms the separation. Physical persistence through real track changes has not been tested here |
| <code>idf.py</code> not found in PowerShell | <code>C:\esp\v6.1\esp-idf\export.ps1</code> exists in the inspected workstation | Historical shell screenshots or logs are not included |
| SPIFFS capacity pressure | Active files total 1,588,052 B, and the partition is 2 MiB. This is above the approximate 75% reliable-use planning figure | No ESP32 mount/free-space log is present. A raw folder sum is not an on-device capacity test |
| I2S buffering and clock updates | Current write callback chunks at 2,048 samples and uses a 1,000 ms I2S write timeout. Clock callback supports 16/24/32-bit widths and mono/stereo reconfiguration | The current implementation is verified. The original defects or earlier values are not in the repository |

## Testing and verification results

This report records static source and asset checks. No firmware build or live ESP32 test was run while preparing this report. The workspace contained no serial monitor log or hardware setup photo. “Passed” below means the listed source or asset check passed. It does not claim that the current source was compiled or that physical playback was tested.

| Test case | Procedure | Expected result | Actual result | Status |
| --- | --- | --- | --- | --- |
| Boot and OLED display | Inspect <code>app_main</code>, I2C setup, OLED creation, and render calls | Firmware mounts SPIFFS and renders the initial title and controls | Source contains the init and render path. No board boot or visible OLED result was captured | Passed, static source review. Hardware unverified |
| Playback of all four tracks | Compare every JSON audio name with <code>spiffs/</code> files and inspect the player open path | Each selection opens and plays its matching MP3 | Four names map to four existing MP3 files. Sound output was not tested | Passed, asset/config review. Playback unverified |
| Mid-sound and rapid switching | Inspect differing-filename path, stop request, state callbacks, and button debounce | New selection replaces the old track without stale pause/resume state | Current source includes stop-before-open logic, callback state synchronization, and 40 ms debounce. Rapid physical presses were not tested | Passed, static source review. Hardware unverified |
| Volume bounds | Inspect default, up/down clamps, saved-volume getter, and display rendering | Percentage and bar remain within 0%–100% | Source defaults to 50, clamps at 0 and 100, and renders saved volume. No on-device bound sweep was run | Passed, static source review. Hardware unverified |
| Mute toggle and track-switch behavior | Inspect the two mute fields, toggle, callback, output, and track-switch path | User mute changes on a click, survives player transitions, and silences output | Source keeps the flags separate, logs each toggle, and zeros samples if either flag is true. No hardware audio test was run | Passed, static source review. Hardware unverified |
| SPIFFS fit | Sum current source file sizes and compare with partition and guideline | Image fits with enough usable filesystem headroom | Raw file payload is 1,588,052 B, below 2,097,152 B but above the 1,572,864 B approximate 75% guideline. Runtime free space was not measured | Raw partition sum passed. Usable headroom unverified |

Evidence placeholders for later completion:

- [Insert Serial Monitor Log Screenshot]
- [Insert Hardware Setup Photo]

## Technical discussion and analysis

### Volume arithmetic

Samples are signed 16-bit PCM. On the ESP32 compiler target, the input promotes to a signed 32-bit <code>int</code> before multiplication by the 0–100 volume value. For maximum-magnitude input, the intermediate stays below 3.28 million, far below the signed 32-bit limit. Division by 100 scales the sample back into the original 16-bit range. A future portability cleanup could make the intermediate type explicit with <code>int32_t</code>, though the current target’s promotion rules already provide that width.

The current curve is linear amplitude scaling. Half amplitude gives approximately 20 log10(0.5), or -6.02 dB. This can sound quieter than a listener expects from a displayed 50%, which motivates a future logarithmic or perceptual curve.

### Bitrate and SPIFFS trade-offs

For four clips of 45 seconds each, bitrate-only estimates for audio payload are approximately 7.20 MB at 320 kbps, 2.88 MB at 128 kbps, 1.44 MB at 64 kbps, and 0.72 MB at 32 kbps. These are decimal byte estimates before MP3 frame overhead, icons, JSON, and filesystem structures. The existing 64 kbps files total 1,441,120 bytes. The current PNG and JSON data add 146,932 bytes, giving the measured source payload of 1,588,052 bytes.

A nominal 2 MiB partition is 2,097,152 bytes, but SPIFFS does not reliably expose the entire partition as file payload. ESP-IDF’s approximate 75% guidance corresponds to 1,572,864 bytes. The current payload is 15,188 bytes above that planning value, so the project should measure free space on the device or trim audio further before treating capacity as settled.

### Mono output and amplifier shutdown

The firmware configures stereo I2S slots and the installed legacy player sets its <code>force_stereo</code> option. The application code does not perform a (L+R)/2 downmix. The MAX98357A can select a mono combination through its SD_MODE resistor configuration. Its shutdown behavior is also controlled by SD_MODE low. Since the repository has no SD_MODE GPIO or schematic, the actual module strap and shutdown state must be confirmed from the physical breakout.

Software mute keeps the I2S clocks and player task running while writing zero PCM samples. A hardware shutdown through SD_MODE can reduce amplifier activity, but it requires a suitable physical connection and a code-level GPIO control path.

## Conclusion and recommendations

The repository describes an ESP32 SPIFFS MP3 player with I2S output, an SSD1306 text interface, track switching, volume control, and a distinct user-mute state. Pin mappings, component lock versions, active playlist entries, and file byte sizes are verifiable from the workspace. The current firmware maps PNG icons but does not render artwork.

Before submission, attach the real serial log and hardware photo, run the playback and mute tests on the board, and record SPIFFS free space from the mounted device. Consider reducing clip sizes to restore a margin below the SPIFFS planning guideline. Fill in all student and course placeholders in the header.
