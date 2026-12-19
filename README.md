# ESP32 SPIFFS Audio Player

## Overview

This ESP32 project plays MP3 clips stored in SPIFFS through an I2S amplifier. A 128 × 64 SSD1306 OLED shows the selected title, playback state, a saved-volume bar and percentage, and a user-mute badge. Four debounced buttons select tracks, control playback and volume, and toggle mute.

The current playlist in <code>spiffs/info.json</code> maps four custom clips to four existing PNG files. The firmware reads the image names into its track model, but <code>AppUi</code> does not draw PNG artwork. The current OLED display is text and graphics only.

Features implemented in the checked-in firmware include:

- MP3 playback from <code>/spiffs</code>
- Next and Prev navigation with safe mid-track switching
- Callback-based audio-player state tracking
- Software volume scaling from 0% to 100%
- A bottom volume bar and percentage readout
- Separate user mute and audio-player mute flags
- A GPIO 23 single-click mute input and top-right MUTE indicator
- 40 ms input debounce

## Demo

- [Download Full Demo Video (MP4)](https://github.com/marklouielibre/audio-player/releases/download/v1.0-demo/Audio.Player.Demo.mp4)
- [View Release Page (v1.0-demo)](https://github.com/marklouielibre/audio-player/releases/tag/v1.0-demo)

## Hardware requirements and pinout

The pin assignments below are confirmed in <code>main/AppAudio.hpp</code>, <code>main/AppUi.hpp</code>, and <code>main/AppButton.hpp</code>. The repository does not include a schematic or hardware photo, so physical wiring should still be checked against the board on the bench.

| Part | Signal | ESP32 pin | Notes |
| --- | --- | ---: | --- |
| ESP32 | I2C SDA | GPIO 21 | I2C controller 0 |
| ESP32 | I2C SCL | GPIO 22 | 400 kHz |
| ESP32 | I2S WS/LRC/LRCLK | GPIO 25 | Amplifier frame clock |
| ESP32 | I2S BCLK | GPIO 26 | Amplifier bit clock |
| ESP32 | I2S TX data | GPIO 27 | Connected to amplifier DIN |
| SSD1306 OLED | I2C address | 0x3C | 128 × 64 display |
| MAX98357A amplifier | DIN | GPIO 27 | ESP32 I2S TX output |
| MAX98357A amplifier | BCLK | GPIO 26 | ESP32 I2S clock |
| MAX98357A amplifier | LRC | GPIO 25 | ESP32 I2S word select |
| MAX98357A amplifier | SD_MODE | No ESP32 GPIO | Software mute is used; physical strap or unconnected state is not recorded |
| Push button | Prev | GPIO 32 | Active-low, internal pull-up |
| Push button | Play/Pause | GPIO 33 | Active-low, internal pull-up |
| Push button | Next | GPIO 14 | Active-low, internal pull-up |
| Push button | Mute | GPIO 23 | Active-low, internal pull-up |

Connect each normally-open button between its GPIO and ground. Firmware enables internal pull-ups and treats a low level as pressed.

No ESP32 GPIO assignment or control for the MAX98357A SD_MODE pin appears in the firmware. User mute is implemented in software by writing zero-valued I2S samples. Whether SD_MODE is physically unconnected depends on the amplifier breakout and cannot be verified from this repository. Check the module’s pull network before leaving that pin floating. On the MAX98357A, SD_MODE low requests shutdown. A resistor strap can select left, right, or a left/right mono mix. See the [MAX98357A/MAX98357B datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX98357A-MAX98357B.pdf).

### Bill of materials

| Item | Repository-confirmed requirement |
| --- | --- |
| ESP32 development board | ESP-IDF target is <code>esp32</code>; exact board SKU is not recorded |
| SSD1306 OLED | 128 × 64 pixels, I2C, address 0x3C |
| I2S amplifier | MAX98357A-compatible I2S input, if using the hardware described for this project |
| Speaker | One speaker supported by the selected amplifier breakout; impedance and power rating are not recorded |
| Momentary push buttons | Four normally-open buttons, GPIO to ground |
| Wiring and power | Match the selected ESP32 and amplifier board requirements; exact supply and wiring are not recorded |

## Software prerequisites

| Tool or component | Verified version or requirement |
| --- | --- |
| ESP-IDF | 6.1.0 in <code>dependencies.lock</code>; target <code>esp32</code> |
| ESP-IDF environment script | <code>C:\esp\v6.1\esp-idf\export.ps1</code> exists in the inspected environment |
| Python | The existing IDF build configuration records Python 3.11.7 |
| <code>idf.py</code> | Supplied by ESP-IDF after its PowerShell environment script is loaded |
| CMake | Project declares a minimum of 3.16 |
| FFmpeg | Needed only to prepare or convert audio assets. No version is pinned in this repository, and no FFmpeg executable was found on the inspected PATH |
| <code>chmorgan/esp-audio-player</code> | 2.0.1 resolved by <code>dependencies.lock</code> |
| <code>chmorgan/esp-libhelix-mp3</code> | 1.0.3 resolved by <code>dependencies.lock</code> |
| <code>espressif/ssd1306</code> | 1.0.5~1 resolved by <code>dependencies.lock</code> |

<code>main/idf_component.yml</code> uses wildcard component requirements. The exact component versions above come from the checked-in lock file. The SSD1306 component README marks its driver as deprecated.

## Project structure

    .
    ├── CMakeLists.txt
    ├── README.md
    ├── LAB_REPORT.md
    ├── dependencies.lock
    ├── partitions.csv
    ├── sdkconfig
    ├── sdkconfig.defaults
    ├── .vscode/
    │   └── settings.json
    ├── main/
    │   ├── AppAudio.hpp
    │   ├── AppButton.hpp
    │   ├── AppNav.hpp
    │   ├── AppUi.hpp
    │   ├── json.hpp
    │   ├── audio_player.cpp
    │   ├── idf_component.yml
    │   └── CMakeLists.txt
    ├── spiffs/
    │   ├── info.json
    │   ├── four MP3 clips
    │   └── four PNG files
    ├── managed_components/
    │   ├── chmorgan__esp-audio-player/
    │   ├── chmorgan__esp-libhelix-mp3/
    │   └── espressif__ssd1306/
    ├── new_audio/       local source audio staging
    ├── spiffs_backup/   local backup of the earlier playlist
    └── build/           generated build and SPIFFS image outputs

<code>new_audio/</code> and <code>spiffs_backup/</code> are local staging and backup directories. They are not referenced by the build. The <code>build/</code> directory contains generated artifacts such as <code>audio_player.bin</code>, <code>audio_player.elf</code>, and <code>storage.bin</code>. It can be regenerated by ESP-IDF.

Generated binaries are local build outputs. Rebuild after source or asset changes before treating them as verification of the current source.

## Flash layout and SPIFFS contents

<code>partitions.csv</code> defines a custom table. The generated partition table in <code>build/partition_table/partition-table.bin</code> resolves the blank storage offset to 0x110000.

| Name | Type | Offset | Size |
| --- | --- | ---: | ---: |
| nvs | data / nvs | 0x9000 | 0x6000 |
| phy_init | data / phy | 0xF000 | 0x1000 |
| factory | app / factory | 0x10000 | 1 MiB |
| storage | data / spiffs | 0x110000 | 2 MiB |

The partition table is at 0x8000. <code>sdkconfig</code> selects a 4 MiB flash size. The storage partition is 0x200000 bytes, or 2,097,152 bytes. <code>main/CMakeLists.txt</code> packages the <code>spiffs/</code> directory into the <code>storage</code> partition with <code>spiffs_create_partition_image(storage ../spiffs FLASH_IN_PROJECT)</code>. The inspected <code>build/storage.bin</code> is 2,097,152 bytes.

The source directory’s current file sizes are:

| File | Bytes |
| --- | ---: |
| chipi_chipi.mp3 | 360,280 |
| low_cortisol.mp3 | 360,280 |
| terranova.mp3 | 360,280 |
| tiktok_mix.mp3 | 360,280 |
| dog.png | 28,050 |
| donkey.png | 40,142 |
| goose.png | 41,100 |
| sheep.png | 37,199 |
| info.json | 441 |
| **Total file payload** | **1,588,052** |

The four MP3s account for 1,441,120 bytes. The PNGs account for 146,491 bytes. The JSON file accounts for 441 bytes. The total is about 1.514 MiB, or 1.588 MB using decimal megabytes. That is 75.7% of the raw 2 MiB partition before filesystem metadata and allocation overhead.

ESP-IDF documents that SPIFFS can reliably use only around 75% of its assigned partition, so the current payload is slightly above that planning guideline. The raw sum is below 2 MiB, and an image artifact exists, but neither fact proves comfortable runtime headroom. The firmware does not report <code>esp_spiffs_info()</code> free-space values. Test mounting and free space on the target, and reduce one or more clips if the filesystem is close to full. See the [ESP-IDF SPIFFS guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/spiffs.html).

<code>main/audio_player.cpp</code> mounts the partition named <code>storage</code> at <code>/spiffs</code>, allows ten open files, and sets <code>format_if_mount_failed</code> to false. SPIFFS is flat, so the audio and image files live in the root of that mount.

The active <code>spiffs/info.json</code> is valid UTF-8 without a byte-order mark. It is an array of objects with three string fields:

    [
      { "animal": "Chipi Chipi", "audio": "chipi_chipi.mp3", "image": "dog.png" },
      { "animal": "Low Cortisol", "audio": "low_cortisol.mp3", "image": "donkey.png" },
      { "animal": "Terranova", "audio": "terranova.mp3", "image": "goose.png" },
      { "animal": "Tiktok Mix", "audio": "tiktok_mix.mp3", "image": "sheep.png" }
    ]

Keep filenames lowercase with underscores and ensure each <code>audio</code> value exactly matches a file in <code>spiffs/</code>. The JSON <code>image</code> values currently preserve the earlier animal PNG mappings. The OLED code does not currently open or draw those images.

## Audio pipeline, volume, and mute

<code>main/audio_player.cpp</code> mounts SPIFFS, then initializes buttons, audio, and the UI. <code>AppNav</code> parses <code>info.json</code> and selects an entry. <code>AppUi</code> constructs a <code>/spiffs/</code> path and calls <code>AppAudio::togglePlay()</code>. <code>AppAudio</code> uses the installed <code>chmorgan/esp-audio-player</code> component to decode MP3 frames and send PCM through I2S.

The I2S channel uses I2S controller 0 in master transmit mode. It starts with 44.1 kHz, 16-bit stereo settings, eight DMA descriptors, 512 frames per DMA buffer, and automatic clearing. The player configuration runs at priority 1 on core 0.

| Callback | Current behavior |
| --- | --- |
| <code>i2s_write_cb</code> | Processes PCM in chunks of up to 2,048 16-bit samples, applies mute and saved-volume scaling, and writes through <code>i2s_channel_write</code> with a fixed 1,000 ms timeout. The player-supplied timeout argument is ignored |
| <code>i2s_clk_cb</code> | Accepts 16-, 24-, or 32-bit data and mono or stereo slots. It disables I2S, reconfigures clock and slot, then attempts to re-enable the channel |
| <code>i2s_mute_cb</code> | Tracks the player library’s internal mute state separately from the user’s mute choice |

Volume is an integer from 0 to 100. It defaults to 50, increases or decreases in steps of 10, and is clamped at both ends. The PCM calculation is linear amplitude scaling. On the ESP32, <code>int16_t</code> samples promote to a 32-bit <code>int</code> before multiplication by the 0–100 volume value. The largest intermediate magnitude is 3,276,800, within the signed 32-bit range. At 50% amplitude, the signal is about -6.0 dB relative to full scale. A linear amplitude control does not sound perceptually linear.

<code>m_user_muted</code> is controlled by <code>toggleUserMute()</code> and displayed through <code>isUserMuted()</code>. <code>m_player_muted</code> is set by <code>i2s_mute_cb</code> during the audio player’s own transitions. The I2S callback outputs silence when either flag is true and otherwise scales by <code>m_vol</code>. <code>getSavedVolume()</code> returns the saved 0–100 setting while muted. The volume is held in RAM and is not persisted through NVS.

When the requested filename differs from <code>m_current_file</code>, AppAudio queues <code>audio_player_stop()</code> before opening and queuing the new file. It retries briefly when the component’s request queue is busy. The cached player state is set from player callbacks instead of a fixed-size expected-state queue. Next and Prev trigger the new sound when the current track is playing, paused, or pending.

## Replacing or adding tracks

The prepared files in <code>spiffs/</code> are MPEG-1 Layer III, 44.1 kHz, 64 kbps, mono. Frame-header inspection gives each active file a duration of about 45.035 seconds and a size of 360,280 bytes. The repository does not contain a log of the historical conversion command, and FFmpeg was not on the inspected PATH. The command below is a reproducible recipe using the requested normalization and encoding settings, not a command run during this inspection:

    ffmpeg -i "input.mp3" -map_metadata -1 -af "loudnorm=I=-14:TP=-1.5:LRA=11" -ar 44100 -ac 1 -c:a libmp3lame -b:a 64k -id3v2_version 0 -write_xing 0 -t 45 "spiffs/new_track.mp3"

For short clips where additional quality is needed, a 128 kbps stereo output may be tried by changing <code>-ac 1</code> to <code>-ac 2</code> and <code>-b:a 64k</code> to <code>-b:a 128k</code>. Check the final SPIFFS size before adopting it.

To add a track:

1. Encode the output to a lowercase underscore filename, such as <code>new_track.mp3</code>.
2. Copy it into <code>spiffs/</code>.
3. Add an entry to <code>spiffs/info.json</code> with <code>animal</code>, <code>audio</code>, and <code>image</code> strings. The image must already exist if it is to be used later.
4. Save <code>info.json</code> as UTF-8 without a BOM.
5. Remove a stale generated SPIFFS image and rebuild:

       Remove-Item .\build\storage.bin -ErrorAction SilentlyContinue
       idf.py build

6. Check the total file bytes and confirm the image generation succeeds. Keep a margin for SPIFFS metadata and its lower reliable utilization.

To calculate the current raw file total in PowerShell:

       (Get-ChildItem .\spiffs -File | Measure-Object -Property Length -Sum).Sum

The checked-in source payload is 1,588,052 bytes. It is below the requested approximate 1.80 MB raw-content ceiling, but above the more conservative 75% SPIFFS planning estimate of 1,572,864 bytes. The 1.80 MB check does not account for filesystem allocation overhead.

The local raw source clips in <code>new_audio/</code> total 6,797,761 bytes, about 6.483 MiB. MPEG audio frame counts estimate their total duration at 7 minutes 4.8 seconds. The active SPIFFS clips are each trimmed to about 45 seconds.

## Build, flash, and monitor

Open PowerShell at the repository root and load the ESP-IDF environment:

    . C:\esp\v6.1\esp-idf\export.ps1
    idf.py --version

Replace <code>COM7</code> with the actual serial port. The following command builds the project, flashes the application and project SPIFFS image, then opens the serial monitor:

    idf.py -p COM7 build flash monitor

Press Ctrl + ] to exit the monitor. ESP-IDF also includes a separate flash-size and partition-table configuration in <code>sdkconfig</code>.

## Controls

| Input | Playlist view | Volume view |
| --- | --- | --- |
| GPIO 33 single click | Play or pause the selected clip | Toggle user mute |
| GPIO 33 double click | Switch between playlist and volume views | Switch between volume and playlist views |
| GPIO 32 release | Previous track | Decrease volume by 10 |
| GPIO 14 release | Next track | Increase volume by 10 |
| GPIO 23 single click | Toggle user mute | Toggle user mute |

The buttons are sampled every 10 ms and accept a changed level after it remains stable for 40 ms. The center button’s single click is delayed to distinguish it from a double click, using a 350 ms interval. The dedicated GPIO 23 mute click is sent on debounced release.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| <code>idf.py</code> is not recognized | Source <code>C:\esp\v6.1\esp-idf\export.ps1</code> in the current PowerShell session |
| A clip is silent or fails to decode | Confirm the filename and JSON mapping, then inspect MP3 headers. Re-encode with loudness normalization and metadata/Xing removal if needed |
| SPIFFS image generation fails or mount is tight | Check exact file sizes, remove unused files, and leave space for filesystem overhead. Raw payload below 2 MiB alone is not sufficient evidence |
| JSON parsing fails | Save valid JSON as UTF-8 without a BOM and verify all three string fields on every entry |
| OLED does not initialize | Check SDA GPIO 21, SCL GPIO 22, I2C address 0x3C, ground, and module power |
| Compiler warns about <code>driver/i2c.h</code> | The checked-in SSD1306 component uses the legacy I2C API. Its README marks the driver deprecated |
| Mute badge follows track changes | The current source separates user mute from player mute. Verify that the firmware on the board is rebuilt from the current source |

## Future improvements

- Persist saved volume with NVS
- Offer a logarithmic or perceptual volume curve
- Add a GPIO-controlled MAX98357A SD_MODE hardware mute
- Expand storage with a microSD card
- Migrate from the deprecated SSD1306 component to the ESP-IDF <code>driver/i2c_master.h</code> and current display APIs
- Render final artwork on the OLED and replace the placeholder PNGs with final artwork

## Verification limits

Source and asset facts above were checked against the current workspace. Physical pin wiring, audible playback, OLED appearance, and runtime SPIFFS free space require the actual ESP32 and connected modules. No historical FFmpeg command log or pre-fix source diff is present in the repository.
