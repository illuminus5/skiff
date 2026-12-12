# Sound+ on Skiff 2.8

The integration starts from Skiff 2.8 revision `8df2d05dd7ded400a22a272ad514db3619814a8b` on `experiment/skiff-2.8-soundplus`. The separate Sound+ snapshot remains the eight-channel baseline.

The integration adds SUPERSAW, WAVETABLE, PALETTE, MIXTUR, BRASSOPHONE and ARC to ANALOG, and MALLET to PHYS. It adds ENSEMBLE, RESO, VOWEL, TAPE ECHO, TRANSIENT, PALME, PING PONG and CLOUDS to CHORUS and SHIMMER to REVERB. The 32 Sound+ factory presets are included. TAPE ECHO's wow and PING PONG's split taps use the full-rate delay ring when DELAY MODE is MONO. Skiff 2.8's STEREO and PING delay modes use their own two-line delay.

## Host checks

After generating the 2.8 headers in `build/gen`:

```sh
cc -O2 -w -Ibuild/gen -Ifirmware/src tests/soundplus_modes_test.c -lm -o build/soundplus_modes_test
build/soundplus_modes_test
```

The focused DSP test passed. The unmodified regression thresholds accepted all 208 golden hashes and reported five CPU overruns on Apple Silicon. A comparison with clean Skiff 2.8 reproduced the same five entries and flagged one additional stock ANALOG preset. The Skiff 2.8 stereo-delay tests passed. The project exchange probe imported a Sound+ SKF3 fixture and a Skiff 2.8 SKF4 fixture, then exported SKF4 for stock 2.8 to read. The fixture covers the project name, track selection, tempo, basic sound parameters and a list entry.

## FM-1 app slot

| Target settings | XIP overflow |
| --- | ---: |
| Skiff 2.8 defaults | 7,112 bytes |
| 44.1 kHz USB | 2,632 bytes |
| 44.1 kHz USB and editor screen casting disabled | 1,268 bytes |

These builds used the existing Sound+ Colima profile. They still used the Skiff 2.8 stereo USB path. The eight-channel route port requires additional flash and target timing verification. The app slot remains 581,564 bytes. No hardware was flashed.
