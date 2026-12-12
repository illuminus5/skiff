# Sound+ on Skiff 2.8

The integration starts from Skiff 2.8 revision `8df2d05dd7ded400a22a272ad514db3619814a8b` on `experiment/skiff-2.8-soundplus`. The separate Sound+ snapshot remains the eight-channel baseline.

The integration adds SUPERSAW, WAVETABLE, PALETTE, MIXTUR, BRASSOPHONE and ARC to ANALOG, and MALLET to PHYS. It adds ENSEMBLE, RESO, VOWEL, TAPE ECHO, TRANSIENT, PALME, PING PONG and CLOUDS to CHORUS and SHIMMER to REVERB. The 32 Sound+ factory presets are included. TAPE ECHO's wow and PING PONG's split taps use the full-rate delay ring when DELAY MODE is MONO. Skiff 2.8's STEREO and PING delay modes use their own two-line delay.

## Host checks

After generating the 2.8 headers in `build/gen`:

```sh
cc -O2 -w -Ibuild/gen -Ifirmware/src tests/soundplus_modes_test.c -lm -o build/soundplus_modes_test
build/soundplus_modes_test
```

The focused DSP test passed with address and undefined-behavior sanitizers. All 176 stock golden hashes matched, and 32 new preset hashes were recorded. The unmodified host CPU thresholds reported five overruns on Apple Silicon. Clean Skiff 2.8 reproduced those five entries and flagged one additional stock ANALOG preset. All 44 dual-core scenes matched across every tested split, and the Skiff 2.8 stereo-delay tests passed. The browser editor and simulated updater tests passed. The emulator matched the native build for 88,200 frames. The updated panel screenshots passed layout and alignment checks. The panel UI tests passed in its standard, legacy converter and no-console builds. The stock FM6 preset GLASS KEYS keeps its name. The Sound+ WAVETABLE preset appears as PRISM KEYS. The project exchange probe imported a Sound+ SKF3 fixture and a Skiff 2.8 SKF4 fixture, then exported SKF4 for stock 2.8 to read. The fixture covers the project name, track selection, tempo, basic sound parameters and a list entry.

## FM-1 app slot

| Target settings | XIP overflow |
| --- | ---: |
| Skiff 2.8 defaults | 7,112 bytes |
| 44.1 kHz USB | 2,632 bytes |
| 44.1 kHz USB and editor screen casting disabled | 1,268 bytes |

The reduced diagnostic target uses `FELUCCA_UAC_48K=0 FELUCCA_CAST=0 FELUCCA_ICONS=0 ./build.sh`. It linked at 580,188 bytes, leaving 1,376 bytes of the 581,564-byte app slot. It uses stereo USB. The eight-channel route port still requires flash and timing verification.

On that configuration, the disassembly check passed TIMER5 at a cost of 22,579 (limit 23,185) and flagged ALNK0 at 20,680 (limit 1,392). Clean 2.8 with the same flags scored 21,009 and 1,356 respectively. These are static estimates from the existing test. No hardware was flashed.
