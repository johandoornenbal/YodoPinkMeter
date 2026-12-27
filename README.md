# YodoPinkMeter

A transparent stereo/mono VST3 and macOS AU mix analyser with a **flat pink-noise reference**, integrated LUFS matching, automatic key detection, playback-average spectrum, perceptually weighted tonal-match score and octave solo.

![YodoPinkMeter interface with live and average tonal-match scores](docs/YodoPinkMeter-tonal-preview.png)

*Rendered interface preview using measured synthetic test data; the bright teal trace is live and the misty grey-green layer is the playback average.*

## Version 0.3.1

- Put YodoPinkMeter on the master bus (normally after the mix processing) or on a track.
- **Auto Match** uses BS.1770 K-weighted, gated integrated loudness to position an ideal pink spectrum at the measured loudness. Press **Reset LUFS**, then play the section you want to measure. Momentary LUFS is also shown.
- Drag the gold horizontal reference line up/down to level-match by ear or sight. Dragging turns Auto Match off; click it again to resume automatic matching. The line is a visual reference only; it does not generate noise or change playback gain.
- **Auto key** is the default in new instances. During playback the analyser estimates the key (major or minor) from the full mix. Allow several seconds for it to stabilise. Choose a tonic manually at any time, or return to Auto. Octave boundaries follow the tonic (A4 = 440 Hz); major/minor does not change the boundaries. A key estimate is a best-effort analysis and can be ambiguous, especially for sparse, modulating or atonal material.
- **Playback average:** the soft grey-green spectrum behind the brighter live line accumulates linear power for the current playback session, including while the editor is closed. It clears on transport stop and starts from scratch on the next play. Hosts that do not provide transport state fall back to callback activity (clears after approximately 750 ms without audio callbacks).
- **Tonal Match /100:** LIVE measures the current smoothed passage; AVG measures the accumulated playback spectrum and clears on transport stop. Ideal pink can still score 100, but the metric also allows a bounded range of natural warm acoustic tonal balances. This avoids unnecessarily penalising musical bass and treble roll-off. The score compares approximately one-third-octave bands, weights the midrange more than the frequency extremes, and ignores overall gain or movement of the gold line. Silence shows —. The user's reference recording of Norah Jones' *Don't Know Why* scored about 91/100 over the full track in v0.3.1 (27 in v0.3.0). This is a tonal-balance guide, not an absolute mix-quality rating. See [the score calibration and research notes](docs/DSP.md#perceptual-tonal-match-score).
- **Resize:** drag the bottom-right corner to enlarge the editor up to twice its original size. The original 980 × 590 remains the default; the size is remembered in the project.
- Hover over an octave to reveal its headphone button. Click to latch that octave solo, click the same button again to return to full mix, or click another octave’s headphone to switch the solo. The gold headphone stays visible while latched. Press and hold elsewhere in a band for momentary audition; release restores the latched solo (or the full mix). The gold reference line remains draggable. The outer bands are clipped to 20 Hz and 20 kHz or Nyquist.
- The display and LUFS always measure the incoming full mix, even when you're auditioning a band. The normal audio path is sample-exact dry, with zero latency. Audition and solo use cascaded fourth-order Butterworth high/low-pass filters and 15 ms transitions; this is a listening aid, not a brick-wall isolation.
- The manual tonic, auto-key mode, auto/manual reference choice, manual reference level and editor size are saved with the DAW session. Solo is not saved with the session, and is cleared by closing the editor or changing key.

Pink noise means approximately equal **power per octave**, not equal power per Hz. The spectrum divides local power by its bandwidth in octaves, so an ideal pink spectrum is horizontal. Many good mixes differ from this curve: consider the reference a starting point for tonal balance, not a mastering target or automatic EQ. LUFS-based matching assumes ideal pink noise from 20 Hz to 20 kHz with the same K-weighted loudness. It does not imply the analysed mix should match the reference at every frequency. Integrated loudness uses 400 ms windows 100 ms apart with an absolute gate and a histogram-approximated relative gate (0.1 LU resolution). It is not a certified broadcast loudness meter.

**0.3.1:** Calibrate the tonal score using a warm acoustic reference. The horizontal pink line and processing are unchanged.

**0.3.0:** Perceptually weighted live and playback-average Pink Match score. No change to audio, the LUFS reference, or saved parameters.

**0.2.0:** Resizable editor, automatic song-key estimation and transport-scoped playback-average spectrum. Existing sessions preserve the manual key selected in earlier versions. The temporary average and detected key are not saved.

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

Core checks cover 44.1/48/96/192 kHz, K-weighted loudness calibration and gating, pink-reference calibration, perceptual tonal-match weighting, natural acoustic roll-off, spectral imbalance rejection and gain invariance, silence and Nyquist handling, key mapping, tonal pitch-class detection, playback averaging and stop/restart, headphone solo toggle/switch and momentary override, exact dry passthrough, octave rejection and release. The wrapper test checks mono/stereo compatibility, parameter state, dry passthrough, manual/automatic key selection, resizing and UI controls. An optional output filename for `plugin_checks` renders a JUCE component screenshot. The visual preview above is a reconstruction of the editor using real analyser data from a synthetic technical test signal; it is not a captured macOS DAW window.

See [DSP notes](docs/DSP.md) and [third-party notices](THIRD_PARTY.md).
