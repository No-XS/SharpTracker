# SharpTracker 64 — Extreme Toekomstideeën

Een backlog voor als we ooit helemaal los willen gaan met extreme C64/SID-functies, sound design en player-engine trucs.

## 1. Echte 6502 Live Pattern/Table Player (`.sid` / `.prg`)
Nu exporteren `.sid` en `.prg` een **delta-stream** (max ~48 KB). Dat werkt superbetrouwbaar, maar een **echte compacte 6502 pattern/table-player** levert:
- **Piepkleine `.sid`-files** (vaak 2–6 KB i.p.v. 49 KB) voor echte C64-demos en games.
- **Onbeperkte songlengte** (geen cap op ticks/bytes meer).
- **Echte rastertijd-meting** in `ST64_SidPlay.exe` op exacte 6502-code i.p.v. stream-afspelen.
- Zelfs optionele **zero-page / self-modifying unrolled `$D400` commits** voor zo laag mogelijke rasterlijnen.

## 2. Extreme Sound Design & SID-Trucs
- **Audio-rate Ringmod / Hard-Sync Macro's:** aparte micro-tabellen om sync/ringmod-ratios per tick mee te moduleren voor metalige, FM-achtige timbres en schreeuwende leads.
- **SID Filter Feedback / Distortion-trucs:** per-instrument macro's die filter-routing (`$D417`), resonance (`F`) en waveform-combinaties (`$31`, `$51`, `$61`, `$71`) in exacte C64-timing schakelen.
- **Sample / Digidrum-kanaal (`$D418` 4-bit PCM / PWM-digis):** optioneel echt 4-bit digi-spoor of korte kick/snare-transients via `$D418` naast de 3 SID-voices (of op één gedropt kanaal).
- **Dual-SID / Stereo-SID (2× `$D400` + `$D420`):** 6 voices, 2 aparte echte filters, stereo panning — in `reSID` direct te draaien!
- **Per-note Microtuning & Pitch-Envelopes:** los van `WTBL`, directe cent-offsets en exponentiële kick-drops.

## 3. Volgende-Generatie Filter Editor (Serum 2 / Vital-niveau)
- **Live Playhead op de curve:** een bewegend stipje op de onderste breakpoint-grafiek dat in realtime meeloopt met `flt_ptr_` en `flt_time_`.
- **Curve-vorming (bezier / tension handles):** tussen twee punten niet alleen lineair, maar ook exponentieel of S-curve (en automatisch zo optimaal mogelijk naar `FTBL`-stappen gekwantiseerd).
- **Presets / Morphen:** direct switchen tussen *Acid Bass*, *Snappy Kick*, *Bandpass Vocal*, *Notch Sweep*, of morph tussen twee `FTBL`-curves.
- **Spectrum / FFT-overlay:** live mini-FFT van de échte `reSID`-output achter de bovenste frequentiecurve.

## 4. Workflow & Live / AI-Hulpmiddelen
- **Ghost Notes / Multi-channel Overlay:** toon subtiel waar de kick/snare of basnoten zitten terwijl je op kanaal 3 de lead schrijft.
- **Euclidean Drum & Arp Generator:** één sneltoets om polyritmische kick/hat/tok-patronen of akkoord-arps te genereren in een pattern.
- **Sidechain-achtige Ducking Macro:** simuleer een pompende bass/pad door `SR`/filter-cutoff op het ritme van het drumkanaal automatisch even terug te trekken.
- **MIDI Keyboard In & OSC/Sync:** jammen op een echt USB-MIDI keyboard (inclusief velocity → filter cutoff of `AD/SR`).
- **Volledige GoatTracker 2 `.sng` Parity & Export:** niet alleen `.sng` (`GTS3/4/5`) importeren, maar ook weer opslaan als `.sng` voor 100% uitwisseling met GT2-muzikanten.
- **Automated Regression Audio Tests:** een headless CLI-check die `song2.sht`, `draxish_anthem.sht` en een `.sng` door `reSID` rendert en Peak/RMS/stilte/clipping controleert na elke grote player-wijziging.

## 5. `ST64_SidPlay.exe` Pro
- **Subtune-selector, song-length timer & playlist** (HVSC-style).
- **6502 Cycle Heatmap per rasterlijn:** laat live in beeld zien *waar* in het PAL-frame (`0..312`) elke SID-schrijfopdracht valt — ideaal voor demo-coders die rastertijd moeten verdelen.
- **WAV / FLAC / Video-oscilloscope export** direct vanuit de player.

---

*Tip voor de volgende sessie:* kies gewoon één punt waar je op dat moment zin in hebt — de basis (1:1 GT2-layout, `reSID`, `1x/2x/4x/8x`, zero-latency `HR_TAKI`, `.sht`/`.sng` import, `.sid`/`.prg` export, `ST64_SidPlay.exe` en de LOG-warped filter editor) staat nu als een huis!
