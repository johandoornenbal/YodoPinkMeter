# YodoPinkMeter

A transparent stereo/mono VST3 and macOS AU mix analyser with a **flat pink-noise reference**, integrated LUFS matching and key-aligned octave audition and latchable solo.

![YodoPinkMeter interface with E3–E4 soloed and E5–E6 hovered](docs/YodoPinkMeter-solo-preview.png)

*Rendered interface preview using measured synthetic test data; the gold headphone marks the soloed octave.*

## First version (0.1.1)

- Put YodoPinkMeter on the master bus (normally after the mix processing) or on a track.
- **Auto Match** uses BS.1770 K-weighted, gated integrated loudness to position an ideal pink spectrum at the measured loudness. Press **Reset LUFS**, then play the section you want to measure. Momentary LUFS is also shown.
- Drag the gold horizontal reference line up/down to level-match by ear or sight. Dragging turns Auto Match off; click it again to resume automatic matching. The line is a visual reference only; it does not generate noise or change playback gain.
- Select the song's tonic (C, C#, D, etc.). A band spans from one tonic frequency to the next, with A4 = 440 Hz. Major/minor does not affect octave boundaries.
- Hover over an octave to reveal its headphone button. Click to latch that octave solo, click the same button again to return to full mix, or click another octave’s headphone to switch the solo. The gold headphone stays visible while latched. Press and hold elsewhere in a band for momentary audition; release restores the latched solo (or the full mix). The gold reference line remains draggable. The outer bands are clipped to 20 Hz and 20 kHz or Nyquist.
- The display and LUFS always measure the incoming full mix, even when you're auditioning a band. The normal audio path is sample-exact dry, with zero latency. Audition and solo use cascaded fourth-order Butterworth high/low-pass filters and 15 ms transitions; this is a listening aid, not a brick-wall isolation.
- The tonic, auto/manual choice and manual reference level are saved with the DAW session. Solo is not saved with the session, and is cleared by closing the editor or changing key.

Pink noise means approximately equal **power per octave**, not equal power per Hz. The spectrum divides local power by its bandwidth in octaves, so an ideal pink spectrum is horizontal. Many good mixes differ from this curve: consider the reference a starting point for tonal balance, not a mastering target or automatic EQ. LUFS-based matching assumes ideal pink noise from 20 Hz to 20 kHz with the same K-weighted loudness. It does not imply the analysed mix should match the reference at every frequency. Integrated loudness uses 400 ms windows 100 ms apart with an absolute gate and a histogram-approximated relative gate (0.1 LU resolution). It is not a certified broadcast loudness meter.

**0.1.1:** Fixes an Apple Clang build error caused by the different unsigned types of `uint64_t` and `size_t`, and cleans up signedness warnings. No change to the audio or interface.

## Build and install on Apple Silicon macOS

Close REAPER (or your DAW) first. Install Xcode Command Line Tools and CMake if needed.

```bash
git clone https://github.com/johandoornenbal/YodoPinkMeter.git
cd YodoPinkMeter
./scripts/build-sign-install-mac.sh
```

As in the other Yodo plugins, the script builds and tests the project, ad-hoc signs VST3 and AU bundles, and installs them into your user Library. Restart the DAW or rescan plugins. The build downloads JUCE 8.0.12 unless `-DJUCE_PATH=/path/to/JUCE` is supplied. Optional environment variables: `YODO_BUILD_DIR`, `YODO_JOBS`, `YODO_VST3_DIR`, `YODO_AU_DIR`.

To remove the plugin, run `./scripts/uninstall.sh`. On other platforms build VST3 using CMake and the platform's JUCE dependencies.

## Tests

```bash
cmake -S . -B build-dsp -DYODO_BUILD_PLUGIN=OFF
cmake --build build-dsp
ctest --test-dir build-dsp --output-on-failure
```

Core checks cover 44.1/48/96/192 kHz, K-weighted loudness calibration and gating, pink-reference calibration, key mapping, headphone solo toggle/switch and momentary override, exact dry passthrough, octave rejection and release. The wrapper test checks mono/stereo compatibility, parameter state, dry passthrough, and UI controls. An optional output filename for `plugin_checks` renders a JUCE component screenshot. The visual preview shown before the initial push is a reconstruction of the planned editor using real analyser data from a synthetic technical test signal; it is not a captured macOS DAW window.

See [DSP notes](docs/DSP.md) and [third-party notices](THIRD_PARTY.md).
