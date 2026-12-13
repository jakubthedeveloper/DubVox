# Platform documentation

Datasheets for the hardware the firmware runs on, kept on disk for quick lookup by people and by the `fx-architect` agent. The PDFs are third-party material, so they are not in the repository: `tools/platform-docs.sh fetch` downloads them into `docs/platform/sources/` and `tools/platform-docs.sh extract` turns them into searchable text in `docs/platform/text/`. Both folders are ignored by git.

Verified facts we rely on are collected in [FACTS.md](FACTS.md), each with its source page.

## Documents

| File | Document | Revision | Source |
|---|---|---|---|
| `esp32-a1s-specification-v2.3` | Ai-Thinker ESP32-A1S module specification | V2.3, 2021-06 | Mirror on GitHub (johnradford49/ESP32-Audio-Kit); Ai-Thinker's own server no longer serves the PDF |
| `esp32-audio-kit-v2.2-schematic` | ESP32 Audio Kit V2.2 schematic (power, audio, module sheets) | V2.2, 2019-04 | Same mirror |
| `es8388-datasheet` | Everest ES8388 codec datasheet, with the register descriptions | Rev 5.0, 2018-07 (Rev 12.0 from 2023 exists, not found at a stable URL) | armdesigner.com mirror |
| `es8388-user-guide` | ES8388 user guide, register setup sequences | 2011-06 | Radxa mirror |
| `esp32-datasheet` | Espressif ESP32 series datasheet | 5.3 | Espressif |
| `esp32-technical-reference-manual` | Espressif ESP32 technical reference manual | 5.9 | Espressif |
| `ads7830-datasheet` | TI ADS7830 8-bit, 8-channel ADC with I2C | SBAS302C | Texas Instruments |

The exact URLs are in `tools/platform-docs.sh`. Mirrors are not official: when a mirror and an official document disagree, the official one wins, and the board itself wins over both (some boards sold as V2.2 carry an AC101 codec instead of the ES8388).

## Searching

- Text files mark each PDF page with a line `=== page N ===`, so a hit can be cited by page: `grep -n -i "<term>" docs/platform/text/<file>.txt`, then look upward for the page marker.
- Tables, figures and schematics lose their layout in text. To see a page as it is, render it with `tools/platform-docs.sh page <file> <page>` (200 dpi PNG in `docs/platform/pages/`, ignored by git) and look at the image.

## Where to look first

| Topic | Where |
|---|---|
| Module pins, which ESP32 pins go to the codec | ESP32-A1S specification, section 4 "PIN definition" (page 12), and the schematic |
| PSRAM and flash on the module | ESP32-A1S specification, page 6 |
| ESP32 memory map, internal SRAM, external memory (PSRAM) | ESP32 datasheet page 4; technical reference manual section 3.3.3 (page 70) |
| I2S peripheral | Technical reference manual chapter 22 (page 415) |
| ES8388 registers and defaults | ES8388 datasheet section 6 (register list on page 2) |
| ES8388 power-up and register sequences | ES8388 user guide |
| ADS7830 command byte and channel codes | ADS7830 datasheet pages 13-14, table 2 |
| Board power, audio path, headphone and speaker amplifier | Schematic sheets |
