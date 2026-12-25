# CKT-DEFECT

Open-source Talking Defect Detector hardware and ESP32-S2 firmware from [Iowa Scaled Engineering](https://www.iascaled.com/).

The [Talking Defect Detector](https://www.iascaled.com/store/CKT-DEFECT) (`ckt-defect`) mimics prototype railroad trackside defect detectors in model form, reporting axle counts, scale speed, direction, temperature, and configurable or randomized defects using spoken audio announcements. It pairs with [`ckt-axle`](https://github.com/IowaScaledEngineering/ckt-axle) optical axle counters and the [`i2c-headunit`](https://github.com/IowaScaledEngineering/i2c-headunit) 4x20 LCD interface.

## Repository Structure

```text
.
├── bin/        # Utility scripts (e.g., menu hierarchy inspection)
├── doc/        # Design notes, config format docs, datasheets, and test plans
├── kicad/      # KiCad schematics, PCB layouts, and KiKit panelization configs
├── pg/         # Production Gerber releases, drill files, and schematic PDFs
└── src/        # ESP32-S2 firmware, build Makefile, codegen tools, and tests
```

## Hardware (`kicad/` & `pg/`)

All hardware designs are created in KiCad, with released fabrication packages (Gerbers, drill files, and schematic PDFs) stored in `pg/`.

- **`ckt-defect`** (`v1.1` / `v1.2` array): Main controller board built around an ESP32-S2 (with PSRAM), featuring an I2S Class-D audio amplifier (`MAX98357A/B`), an on-board `TMP1075` I2C temperature sensor, MicroSD card slot (SPI) for external configuration files and custom vocabularies, dual-track occupancy and axle-counter sensor inputs (`ckt-axle`), an auxiliary relay output (e.g., PTT), and an I2C interface for the `i2c-headunit` 4x20 LCD display.
- **`ckt-defect-array`** (`v1.2`): 3x1 KiKit panelization of the `ckt-defect` PCB (generated via `kicad/ckt-defect/run-kikit` and `ckt-defect-array.json`).

## Software (`src/`, `bin/`)

- **`src/ckt-defect/`**: ESP32-S2 Arduino firmware implementing I2S audio playback and DSP (volume, radio noise/popcorn effects, PTT delay), dual-track axle counting and speed/direction measurement, configurable message token parsing, LCD menu system, SD card configuration and external vocabulary loading, and embedded default vocabulary/sound effects.
- **`src/tools/`**: Python tooling including `gen_codec.py` (configuration bitstream codec generator and NVM coverage verifier) and `unpack_config.py`.
- **`src/test/`**: Host-side tests for configuration, menu navigation, message parsing, and codec round-trip verification (`test_codec_roundtrip.py`).
- **`bin/`**: Utility script for inspecting the menu tree (`bin/menu-tree.py`).

### Building and Uploading

Building requires [`arduino-cli`](https://arduino.github.io/arduino-cli/) with the ESP32 core (`esp32:esp32@3.3.12`), Python 3 (with `pyyaml` and `pyserial`), and `esptool`:

```bash
arduino-cli core install esp32:esp32@3.3.12
cd src
make compile         # Regenerate config codec and compile firmware
make upload          # Flash application firmware to /dev/ttyACM0 (preserves NVS)
make upload-fresh    # Flash bootloader, partitions, and application firmware
make release         # Create a merged release binary in src/releases/
make terminal        # Open a 115200-baud serial console (miniterm.py)
```

## Credits

- **Voice Library**: Portions of the voice library used by the Talking Defect Detector are derived from the [LibriTTS-R](https://www.openslr.org/141/) speech corpus (*LibriTTS-R: A Restored Multi-Speaker Text-to-Speech Corpus*, Yuma Koizumi, Heiga Zen, Shigeki Karita, Yifan Ding, Kohei Yatabe, Nobuyuki Morioka, Michiel Bacchiani, Yu Zhang, Wei Han, and Ankur Bapna), licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Source audio was processed and adapted for use in this product; no endorsement by the original authors is implied.
- **Pneumatic Horn Sound Effect**: Based on "[Pneumatic Horn, Double #3](https://bigsoundbank.com/sound-1832-pneumatic-horn-double-3.html)" (Sound #1,832) by Joseph Sardin on [BigSoundBank](https://bigsoundbank.com/), released into the public domain under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) and resampled for use in this product.

## License

Like all public Iowa Scaled Engineering designs, this project is both open-source hardware and open-source software:

- **Hardware** (`kicad/`, `pg/`, `doc/`): Licensed under the [Creative Commons Attribution-ShareAlike 3.0 Unported License (CC BY-SA 3.0)](https://creativecommons.org/licenses/by-sa/3.0/).
- **Software** (`src/`, `bin/`): Licensed under the [GNU General Public License v3.0 (GPL-3.0)](https://www.gnu.org/licenses/gpl-3.0.html).
- **Third-Party Audio Assets**: Licensed under their respective licenses as noted under [Credits](#credits).

See [LICENSE](LICENSE) for full license details.
