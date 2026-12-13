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

The reduced diagnostic target uses `FELUCCA_UAC_48K=0 FELUCCA_CAST=0 FELUCCA_ICONS=0 ./build.sh`. It linked at 580,188 bytes, leaving 1,376 bytes of the 581,564-byte app slot. It used stereo USB for the initial diagnosis. The eight-channel results are below.

On that configuration, the disassembly check passed TIMER5 at a cost of 22,579 (limit 23,185) and flagged ALNK0 at 20,680 (limit 1,392). Clean 2.8 with the same flags scored 21,009 and 1,356 respectively. These are static estimates from the existing test. No hardware was flashed.

## Eight-channel FM-1 profile

Build with the existing FM-1 toolchain and SDK:

```sh
FELUCCA_USB8=1 ./build.sh
```

This UAC1 profile advertises eight discrete 16-bit channels at 44.1 kHz. Channels 1–6 carry the six tracks as mono stems after the track's insert, slicer, mute, duck, level, and pan. Channel 7 carries the reverb's mono return. Channel 8 carries the combined chorus and delay mono return. The stereo DAC mix is independent of the USB channel map. The profile has fixed routes. It keeps editor screen casting and disables parameter icons by default to fit the FM-1 slot.

The mixer computes each track's stereo sum from the same samples it adds to the DAC mix. Each track has its own aligned block. The main core clears the blocks before rendering and packs the USB frame after the worker completes. Reverb and the combined modulation and delay return are captured at their bus boundaries. The transport publishes only complete frames and repeats the entire previous frame on underrun.

For a host check after generating the firmware tables:

```sh
cc -O2 -w -Ibuild/gen -Ifirmware/src tests/usb8_test.c -lm -o build/usb8_test
build/usb8_test
cc -O2 -w -DFELUCCA_USB8=1 -DVOICES_2CORE=8 -pthread -Ibuild/gen -Ifirmware/src tests/dualcore_test.c -lm -o build/dualcore_usb8
build/dualcore_usb8
python3 tests/target_budget.py build/felucca.dis
```

The target checks use disassembly estimates. The block mixer and effects bus processor are out of line, so the ALNK0 figure is for the interrupt itself. The existing per-function budgets for the track, spread, and lane pan loops still apply. Physical stream timing, enumeration and audio on the FM-1 need hardware observation.

The built app uses 581,488 of 581,564 bytes, leaving 76 bytes of flash. Static data uses 92,792 of 94,208 bytes. The shared pool keeps 8,252 bytes free, and RAM code plus scratch uses 30,808 of 32,512 bytes. All target budgets passed with their existing thresholds. ALNK0 scored 316 and TIMER5 scored 22,251. The default Apple Silicon host CPU check still flags the same five entries observed on clean Skiff 2.8. Audio hashes matched for all 208 renders, and the DAC and USB stem samples matched across all tested splits in 44 dual-core scenes. The USB test verified eight-channel descriptors, every slot's PCM ordering, independent track isolation, wraparound, underrun repetition, overrun handling, SHIMMER on channel 7, and each extended chorus or delay mode on channel 8. The package passed the simulated OTA entry and loader tests. No FM-1 was flashed.

## Flash headroom build

The responsive-FX build filled the 581,564-byte app slot. The flash headroom build stores the same glyph offsets, bearings, advances and dimensions in six-byte records. The compressed bitmap data, font metrics, engine and effect code, preset values, controls and eight-channel map are preserved.

The verified FM-1 application is 580,168 bytes, freeing 1,396 bytes. The 3,948 panel references and 208 audio renders matched. The existing target budgets and the simulated upgrade and rollback checks passed. The host CPU regression still reports the five entries that also exceeded budget on stock Skiff 2.8. No firmware was written to the instrument during this work.

### Accepted baseline

On December 13, 2026, the FM-1 rebooted after installing the flash headroom build and macOS enumerated eight USB inputs at 44.1 kHz. The user confirmed the panel looked and sounded the same. The local Git tag `soundplus-2.8-baseline` pins the tested source at `3066f34`.

The firmware is [skiff-2.8-soundplus-usb8-flash-space.fwsc](build/soundplus-usb8-flash-space/skiff-2.8-soundplus-usb8-flash-space.fwsc). Its SHA-256 is `7e6079194f040e17972253cd0976b05cd63a2e05eef514ab3b65bafe8d7e7b6d`. The instrument's pre-update backup is in the same build directory.
