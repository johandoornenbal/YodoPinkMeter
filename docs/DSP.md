# Signal flow and calibration

Input -> raw stereo spectrum tap and K-weighted loudness -> dry / octave solo or momentary audition -> output.

The packed stereo FFT runs on a processor-owned background worker, not the audio thread or editor timer. Fixed analysis windows are processed at approximately 12 hops per second during playback. It uses a Hann window with power correction, 32768 samples at 44.1/48 kHz, 65536 at 88.2/96 kHz, and 131072 above 128 kHz. A bounded latest-sample ring uses atomic float access. The graph estimates energy in one-sixth-octave regions (with a minimum two-bin bandwidth at low frequency), normalises by the region's bandwidth in octaves, and smooths power over time. Left and right power are summed; a mono track is measured once, not duplicated. Bins above Nyquist are hidden.

For the long-term spectrum, each analysis frame contributes its **linear** band power to a running mean; only the resulting mean is converted to dB/octave. The worker starts at the transport start sample rather than the moment the editor opens. It processes overlapping fixed-size windows with equal time weight. A stop/restart changes the transport epoch and immediately discards the previous mean; an inactivity watchdog handles hosts that stop delivering callbacks. Hosts that do not expose a play state cannot distinguish stopped monitoring from playback while callbacks continue. The initial incomplete FFT window is not included; extreme offline render speeds or sustained worker starvation can skip frames when the bounded ring wraps.

Automatic key detection builds a chromagram from interpolated spectral peaks around 55–2200 Hz, with quieter/high-frequency peaks down-weighted to reduce harmonic domination. It accumulates normalised pitch classes for the playback session and correlates them with major/minor tonal profiles. At least 24 pitched frames and five stable estimates are required; weak, uniform or ambiguous input does not force a new key. The key can be overridden manually, and the previous detected tonic remains usable while the next session is being analysed.

Given a flat pink spectrum with octave power P, its expected K-weighted power is P times the log-frequency integral of the squared K-weighting response between 20 Hz and 20 kHz (bounded by Nyquist). The LUFS reference is therefore integrated loudness minus the K-weighted pink correction, which is approximately 10.7 dB at 48 kHz. The pink line is a comparison line, not a generator.

Integrated loudness applies a K-weighting shelf and RLB high-pass, stereo power summation, and 400 ms mean-square windows with 75% overlap. It gates below -70 LUFS and then below 10 LU relative to the absolute-gated average. An energy histogram at 0.1 LU resolution bounds memory usage over arbitrary song lengths. Silence does not drag the measured integrated level to zero. This is a practical approximation of the BS.1770 measurement, not a certified compliance meter.

## Perceptual tonal-match score

A flat pink-compensated spectrum represents equal energy per octave. A simple unweighted error would give deep bass or extreme treble the same importance as the more sensitive midrange. The score instead uses an original, ear-inspired weighting:

- [ISO 226:2023, Normal equal-loudness-level contours](https://www.iso.org/standard/83117.html) describes normal human sensitivity to pure tones at specified listening levels, under controlled conditions. Those contours are level-dependent, and digital dBFS/LUFS alone cannot establish acoustic SPL at the ear.
- [AES Loudness Basics](https://aes.org/resources/audio-topics/loudness-project/loudness-basics/) explains why the ear is especially sensitive around 1–5 kHz. A practical shape metric should not confuse frequency-dependent sensitivity with the K-weighted programme loudness used for the separate LUFS meter.
- The [IEC A-weighting response formula, as documented by Ansys](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/pdf/Ansys_Sound_Analysis_and_Specification_Users_Guide.pdf#page=185) provides a reproducible smooth sensitivity shape. The plugin uses its magnitude normalised at 1 kHz, raised to 0.7 (equivalent to 35% of the usual A-weighting power exponent), to retain more musical bass than full A-weighting would. An additional gentle upper-treble taper, 1/sqrt(1+(f/12000)^4), reduces the importance of the highest bands.

This is not a standardised psychoacoustic model or a claim that all good mixes are pink. Commercial tonal-balance tools also offer [different targets for different reference material and genres](https://downloads.izotope.com/docs/tonal-balance-control/meters-and-target-curves/index.html). The chosen weighting and the score scale are intentionally heuristic, designed to be useful as an EQ/tonal-balance guide rather than a hearing test or a universal mix-quality rating.

### Warm acoustic calibration (v0.3.1)

A single flat-pink target penalised the natural low-bass and high-treble roll-off of acoustic mixes. The uploaded reference recording of Norah Jones' *Don't Know Why* was measured with the same FFT, smoothing and playback-average code used in the plugin. Its full-track score was 26.77 on the original metric, even though its tonal balance is the user's preferred reference. The calibrated score is 90.54 at both 44.1 kHz (the source rate) and 48 kHz. No audio, score-per-frame data, recording-specific spectral bins or other recording assets are included in this repository.

The score now compares against a bounded **family of broad curves**: ideal pink at one end and a smooth warm acoustic spectrum at the other. The warm endpoint is defined analytically by three broad frequency bends, not by reproducing the reference recording's individual spectral peaks:

`W(f) = -10 * [log10(1+(100/f)^4) + log10(1+(f/1000)^2) + log10(1+(f/14000)^8)]`

A single warmth parameter a in {0, 0.1, ..., 1} selects a candidate offset a * W(f). The three bends allow low-bass roll-off, a natural decline through the upper mids/treble, and a steeper decline at the very top. The shape has no individually fitted bands. The best candidate determines the score. Positive treble slopes, strong peaks, deep holes and excessive darkening remain penalised. The gold horizontal reference and its LUFS level matching still represent ideal pink noise.

The algorithm operates on the same live and averaged octave-power spectra already displayed:

1. Combine the logarithmically spaced spectrum points into 30 approximately one-third-octave bands by averaging linear powers. Exclude bands that extend beyond the available analysis range (49% of the sample rate).
2. Calculate each band's importance at its geometric centre frequency using the softened A response and treble taper above. For each of the 11 candidate curves, divide the measured band powers by the candidate powers and calculate their perceptually weighted arithmetic mean. This gives a level-matched candidate independent of overall gain or the draggable visual reference.
3. Calculate the weighted RMS difference in dB from each level-matched candidate. Clamp extremely deep nulls to 60 dB below the strongest band for numerical stability. Use the smallest weighted RMS error E.
4. Map E to a score: `100 * exp(-0.5 * (E / 6)^2)`. For orientation, 0, 3, 6, 9 and 12 dB give 100, 88, 61, 32 and 14 respectively. Ideal pink can still reach 100; an ideal smooth warm curve can as well. The 6 dB scale is a design choice.
5. The live score follows the existing smoothed live trace (roughly a half-second time constant during playback). The average score is recomputed from the accumulated linear-power spectrum, not the arithmetic mean of individual scores. A silent/near-silent analysis frame (peak below -85 dB/oct) hides the live score even while the spectrum smoothing decays; an all-silent average also has no score. The playback average score clears with its spectrum on stop. Both scores use the input before audition and run on the analysis worker, leaving the audio thread untouched.

Validation: on the deterministic synthetic signals in the test suite, ideal pink is near 100; white noise's rising octave-power slope scores about 53. An identical narrow, 12 dB Gaussian-shaped boost centred at 40 Hz, 2.5 kHz and 15 kHz gives roughly 99, 84 and 95 respectively. An independently constructed warm acoustic spectrum scores about 99; deliberate 15 dB bass buildup, 12 dB harsh peak, 15 dB wide midrange deficit and excessive high-end roll-off lower the score to approximately 66, 78, 64 and 35. Tests also cover gain changes, single sine, silence, Nyquist exclusion, and average lifecycle.

As a separate offline check using the uploaded recording, a +12 dB peak at 2.5 kHz (Q=1), a +15 dB bass shelf at 250 Hz, and a -18 dB treble shelf at 1.5 kHz gave scores of 65.44, 71.66 and 25.29 respectively. The original recording scored 90.54. These are aggregate measurements only.

### Independent full-track check

At 44.1 kHz, the v0.3.1 analyser measured these playback-average scores using the same fixed-hop FFT windows as the plugin. Each input was decoded to interleaved stereo float32 at its original sample rate.

| Recording | Role | AVG /100 |
| --- | --- | ---: |
| Norah Jones — Don't Know Why | Calibration | 90.54 |
| Paul Simon — 50 Ways to Leave Your Lover | Independent check | 93.88 |

The Paul Simon recording scored highly with the existing curve, so no additional fitting was needed. These readings apply to the specific masters tested. Other releases or shorter playback selections may give different scores. Neither recording is distributed with the project.

The metric was calibrated to one acoustic reference and checked against a second recording and synthetic stress tests. It has not yet been validated against a broad collection of genres, listening levels or preferences. A low score is a prompt to investigate, not an instruction to EQ a mix until it reaches 100.

Audition selects the octave containing the clicked frequency relative to the selected tonic and A4=440 Hz. Two cascaded biquads per edge form fourth-order Butterworth high-pass and low-pass filters. A linear 15 ms fade between dry and filtered output avoids abrupt changes. Switching bands fades through dry and resets the new filters. Both latchable headphone solo and hold audition select a single band and use the same DSP. Hold audition temporarily overrides a latch, then restores it. Neither affects metering or is persisted. The latch clears when the editor closes, song key changes or processor state is reset. No limiter, gain change, latency or noise injection is present during normal listening.
