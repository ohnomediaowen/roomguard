# RoomGuard — live room-noise & feedback suppressor (VST3 / AU / Standalone)

RoomGuard is an original plugin that does the jobs of the usual live-sound cleanup tools in one
insert: an **automatic feedback suppressor** (the "auto-notch" technique used by hardware feedback
eliminators), an **adaptive / learned room-noise reducer** (the single-fader "noise suppressor" style),
a **rumble filter** for turntable/stage thump, and a **downward expander**. It is built to run on a
dedicated *VST host computer* that sits between your DVS rig and the PA.

```
 in ─► Rumble HPF ─► Feedback notch bank ─┬─► Spectral noise reducer ─► Expander ─► Output / Mix ─► out
      (24 dB/oct)    (up to 16 narrow     │      (Adaptive or Learned
                      auto-notches)       │       room profile)
                                          └─► 4096-pt FFT feedback detector drives the notches
```

Latency: 512 samples (10.7 ms @ 48 kHz; 1024 samples @ 88.2/96 kHz), reported to the host.

---

## 1. The one rule for DVS: never put it on the timecode

Serato, Traktor, rekordbox and VirtualDJ steer the decks by decoding a **steady control tone** from the
timecode vinyl/CDs. A feedback suppressor is designed to find exactly that kind of steady narrow tone
and notch it out, and a noise reducer treats steady tones as "noise". Inserted between the turntables and
the DVS interface, RoomGuard would break tracking.

So RoomGuard always goes **after** the DJ software — on the mic, and/or on the finished mix on its way
to the speakers. That is also where room noise and feedback actually happen.

## 2. Rigs

### Rig A — MC / hype mic (most feedback happens here)
```
 Turntables ─(timecode)─► DVS interface ─► DJ laptop (Serato/Traktor/rekordbox) ─► DJ mixer ─► PA
                                                                                      ▲
 Mic ─► VST-host computer audio interface IN ─► RoomGuard ("Mic - MC / Hype") ─► OUT ─┘ (line/mic channel)
```

### Rig B — whole-mix protection (turntable howl, booth feedback, stage rumble)
```
 DVS rig ─► DJ mixer MASTER (or BOOTH) out ─► VST-host computer IN ─► RoomGuard ("DJ Master - Turntable
                                                                    Howl Guard" / "Booth Monitor") ─► amps
```
Use Rig A and Rig B together by running two instances (two input/output pairs on the host's interface).
On the master, keep the Noise Reducer **off** (the preset does this) — music is not room noise.

### Hosting it on the local VST computer
* **Easiest:** run the included **RoomGuard Standalone** app. It is a host on its own: pick the audio
  interface, input and output in *Options → Audio/MIDI Settings*, and it runs. No DAW needed.
* **Any VST3 host** works too, e.g. Element (free, Win/Mac/Linux), Cantabile (Windows), Gig Performer,
  Carla, Reaper, Ableton Live, or MainStage/Logic via the AU on a Mac.
* Use an ASIO driver on Windows (Core Audio is fine on Mac). Buffer 64–128 samples keeps total
  added delay around 13–16 ms.
* Use a different audio interface for the host computer than the one your DVS uses — the DVS
  interface stays dedicated to the DJ software.

## 3. Sound check (2 minutes)

1. **Learn the room.** With the PA on but nobody talking and nothing playing, press **Learn Room**,
   wait 3–5 seconds, press it again. The noise reducer switches to *Learned Profile* and the profile is
   saved with your host session/preset.
2. **Ring out the mic.** Feedback suppressor *On*, *Fixed* off. Slowly raise the mic gain (or walk the
   mic toward the speakers) until you hear the first hint of ringing. RoomGuard drops a red notch on the
   spectrum. Keep going until 3–6 notches are set, then back the gain off ~3 dB.
3. **Lock them.** Turn **Fixed** on so the ring-out notches stay put for the night. Turn it off if you
   want "live" notches that slowly lift after the **Hold** time once the danger is gone.
4. **Reset Notches** clears everything (e.g. after moving the speakers).

## 4. Controls

| Section | Control | What it does |
|---|---|---|
| Rumble | Cutoff (15–300 Hz) | 24 dB/oct high-pass. 25–35 Hz on a master, 80–120 Hz on a vocal mic. |
| Feedback | Sensitivity | Higher = catches feedback sooner and quieter (more risk of notching sustained tones). |
| | Max Depth | Deepest cut any notch may reach. Notches start shallow and deepen only if the ring persists. |
| | Notch Q | Width. 30–60 is transparent; very high Q is narrower but must hit the frequency precisely. |
| | Hold | How long a live notch stays before it starts lifting (1.5 dB/s). |
| | Notches | Maximum simultaneous notches (1–16). When full, the shallowest live notch is recycled. |
| | Low / High Limit | Frequency range the detector watches. |
| | Fixed | Notches never lift or get recycled. |
| | Music Guard | Ignores peaks that have strong harmonics (musical notes). Keep on for program material; turn off on a speech-only mic for the fastest response. |
| Room Noise | Amount | Maximum reduction (0–40 dB). 10–15 dB is natural; beyond 20 dB expect artifacts. |
| | Sensitivity | How aggressively it decides something is noise. |
| | Mode | *Adaptive* tracks the noise floor continuously; *Learned Profile* uses the captured room. |
| Output | Expander | 1:4 downward expander below Threshold, to sink what is left between phrases. |
| | Output / Mix | Make-up gain; dry/wet (latency-aligned, so partial mix doesn't comb-filter). |

Factory presets: *Mic - MC / Hype*, *Mic - Loud Club*, *DJ Master - Turntable Howl Guard*,
*Booth Monitor*, *Recording - Clean Room Noise*.

## 5. Getting the plugin files

### Option 1 — let GitHub build the installers (no tools needed)
1. Open the repo's **Actions** tab and click the latest **Build installers** run
   (or click **Build installers → Run workflow** to start one).
2. When it finishes (~15–20 min), scroll to **Artifacts** and download
   **RoomGuard-Windows-installer** (`.exe`) or **RoomGuard-macOS-installer** (`.pkg`).
3. Run it. Windows: if SmartScreen warns, click *More info → Run anyway*.
   Mac: if it is blocked, open *System Settings → Privacy & Security* and click *Open Anyway*.
   The installer puts `RoomGuard.vst3` in the system VST3 folder (plus the AU on Mac) and the
   standalone app in Program Files / Applications.
4. Push a tag such as `v1.0.1` to also publish the installers as a GitHub Release.

### Option 2 — build locally
Requirements: CMake 3.22+, and Visual Studio 2022 (Windows, "Desktop development with C++"),
Xcode (Mac), or GCC/Clang plus the packages listed in the workflow (Linux). JUCE is downloaded automatically.
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```
Results are in `build/RoomGuard_artefacts/Release/` (`VST3/`, `AU/`, `Standalone/`).

### Install
* **Windows:** run `RoomGuard-<version>-Windows.exe`, or copy `RoomGuard.vst3` to `C:\Program Files\Common Files\VST3\`. `RoomGuard.exe` runs anywhere.
* **macOS:** copy `RoomGuard.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and `RoomGuard.component` to
  `~/Library/Audio/Plug-Ins/Components/`. Because the build is not notarized, clear the download flag once:
  `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/RoomGuard.vst3 ~/Library/Audio/Plug-Ins/Components/RoomGuard.component`
* **Linux:** copy `RoomGuard.vst3` to `~/.vst3/`.

Rescan plugins in your host.

## 6. Verified behaviour (offline test suite, `RoomGuardTests`)

The tests simulate a real PA loop — talker + room noise → RoomGuard → clipping amp → resonant room
with 12 ms delay → back into the mic, with loop gain above 1 at 820 Hz and 2.7 kHz:

| Test | Result |
|---|---|
| Neutral settings reconstruct the input | 138.6 dB SNR (bit-transparent in practice) |
| Without RoomGuard | loop runs away to clipping (−3.2 dBFS RMS of pure howl) |
| With RoomGuard | stable: 4 notches placed, 2.7 kHz howl −57 dB, pauses back at room-noise floor (−58 dBFS) |
| Room noise, adaptive mode (Amount 15 dB) | noise floor −9.2 dB, voice level unchanged (0.0 dB) |
| Room noise, learned profile | noise floor −13.3 dB, voice level unchanged (0.0 dB) |
| Sustained harmonic chord, no feedback | 0 false notches (Music Guard) |

Run them yourself: build, then run `RoomGuardTests` (it exits non-zero on failure).

## 7. Honest limits
* The noise reducer is classic spectral DSP, not a neural-network voice isolator. It is excellent on
  steady noise (HVAC, hum, fans, crowd bed between phrases) and gentle on everything else; it will not
  separate a voice from a loud crowd the way an AI "voice isolation" tool does.
* Any automatic feedback detector can mistake a long, pure, steady tone (e.g. a held sine sub) for
  feedback. On the master: keep *Music Guard* on, keep the range low (preset: 40–400 Hz) and the depth modest.
* Gain before feedback still starts with physics: speaker placement behind the mic and a directional mic
  give more headroom than any processor.

## 8. Project layout
```
Source/dsp/RoomGuardEngine.h   all DSP (header-only, real-time safe)
Source/PluginProcessor.*       parameters, presets, state (incl. learned profile)
Source/PluginEditor.*          UI: live spectrum with notch markers, meters, controls
Tests/EngineTests.cpp          closed-loop feedback, noise-reduction and transparency tests
Tools/Snapshot.cpp             dev-only headless UI screenshot tool (-DROOMGUARD_BUILD_SNAPSHOT=ON)
.github/workflows/build.yml    Windows / macOS / Linux CI builds
```
RoomGuard is an independent implementation of publicly documented techniques (automatic notch
feedback suppression, spectral noise reduction); it contains no code from any commercial product.
Built with JUCE 8 (AGPLv3 / commercial licence — see juce.com if you plan to sell it).
