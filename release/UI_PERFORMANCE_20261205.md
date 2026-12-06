# Skell Smile — moon settings and native UI performance pass

Base revision: 448e4315b5a8a93b5938bea2d63bd7a036cf1e28. JUCE 8.0.4 commit 51d11a2be6d5c97ccf12b4e5e827006e19f0555a, reused local SDK and disconnected CMake cache.

- Native actual-editor offscreen scenes (7) validated with Quick4 PNG CRC/dimensions and visually inspected after repair.
- Native Quick4 XTest mouse hover, drag, moon toggle, sync, skin, lite and corruption passed with Openbox on private Xvfb. No actual Windows FL Studio claim.
- Native Linux Debug VST3 and capture adapter built. The capture adapter no longer has the duplicate standalone macro; the sysroot ALSA header reports a third-party signedness warning.
- 48 real JUCE audio cases (16 presets x 48/96/192 kHz, 240 x 256 frames stereo each, including intensity/corruption changes): all output hashes exactly match baseline. Stand-in DSP, transport, identity and package verifier passed.
- Initial paired full-editor snapshot means (30 warm repaints, Debug build): idle 36.30 -> 8.05 ms; active 39.74 -> 7.97 ms; compact 26.68 -> 4.96 ms; large 59.61 -> 14.03 ms. These are offscreen full-frame raster times, not FL Studio CPU or animation FPS. Final packaging recapture also passed.
- Native Debug processor benchmark (mean block time) 263.16 -> 239.67 us (~8.9% lower); timings depend on shared machine load. All audio matched.
- Cached atmospheric fog instead of continuously compositing full-width animated bands; adaptive mascot refresh, no global skin state. Existing five parameter IDs and 16 preset indices retained.
- Windows build/pluginval and sustained physical host multi-instance testing still required for the new revision.
