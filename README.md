<p align="center"><img src="assets/icons/app-128.png" width="96" alt="logo"></p>

<p align="center"><b>English</b> · <a href="README.es.md">Español</a></p>

# FPV-PitScope

![Demo of the app: recommended 5.8 GHz channels, race tracking, race report, ELRS 2.4 GHz advice and analog video](docs/img/demo.webp)

FPV channel analyzer and race assistant for **Windows and Linux**, with a built-in **analog** 5.8 GHz video receiver. It
uses an **RTL8812BU** USB WiFi adapter as an SDR (or, for the 5.8 GHz analyzer and analog video, an **ESP32-C5** board),
and it can connect to a **[RotorHazard](#rotorhazard)** timer:

- **5.8 GHz analyzer:** recommends video channels for several pilots, and **race tracking** follows them. Save your
  pilots and heats, or take them from RotorHazard.
- **Can connect to [RotorHazard](#rotorhazard):** it takes the pilots and channels of the current heat, starts and stops race
  tracking with the timer, and adds each pilot's laps to the race report (desktop app, with a plugin).
- **2.4 GHz analyzer:** shows how busy the band is and suggests how to set up ELRS.
- **Analog video:** NTSC and PAL, with snapshots and MP4 recording. **HDZero video** with its OSD
  (720p60, 540p and 1080p30, one antenna: [details](#hdzero)).

**Web version** of the 5.8 GHz analyzer and of analog video, with the adapter (in Chrome on a computer; new) or with an
ESP32-C5 board (video in low resolution and approximate colour, experimental): [pwn3dp4nd4.com/FPV-PitScope](https://pwn3dp4nd4.com/FPV-PitScope/), in Chrome or
Edge on a computer or in Chrome on Android. It fits a phone screen, installs as an app and works offline
([details](#esp32-c5-board-pitscope-c5-firmware)).

**For full video on a phone or a headset, or to use both antennas, use
[kepyur](https://github.com/gilankpam/kepyur):** it receives analog and HDZero on Android and Meta Quest 3 / 3S and can
combine the adapter's two antennas (this app uses one). It also has a web version for Chrome and Edge, analog only.

Adapters: any RTL8812BU — BrosTrend AC1200 (AC1L/AC3L/AC5L, USB `0bda:b812`), TP-Link Archer T4U v3
(`2357:0115`), T3U (`2357:012d`), T3U Plus (`2357:0138`), Linksys WUSB6300 **V2** (`13b1:0045`; the V1,
`13b1:003f`, is an RTL8812AU and won't work). Tested with a BrosTrend AC1200 (`0bda:b812`).
A **USB 3 port** is needed for 40 MS/s (on USB 2 it works with less, at 20 MS/s or lower).

**Which USB 3 port:** plug the adapter **straight into a rear USB 3 port on the motherboard** that hangs off the
CPU's USB controller (on AMD boards, one that does not share the chipset's controller), with no hub, extension
cable or case front-panel port. On some USB 3 controllers the adapter locks up every few seconds (the picture
drops for a moment; see [docs/windows-usb.md](docs/windows-usb.md#5-cortes-del-flujo-según-el-puerto-usb-3), in
Spanish). Measured on an AMD PC: on a chipset port shared with mouse, keyboard and USB audio, ~26 lock-ups in
5 minutes; on a port of the CPU's controller, none.

## Download

Windows 10/11 x64: download the `.zip` of the latest version from
[Releases](https://github.com/Pwn3dP4nd4/FPV-PitScope/releases/latest), unzip it and double-click
`FPV-PitScope.exe`. The first time, install the adapter's WinUSB driver from the app: *File → Install adapter driver* (see
[Windows 10/11](#windows-1011), step 3). The same page has an x64 Linux binary (it needs the system's Qt 6, Qt 6
SerialPort and libusb libraries, and the `ffmpeg` program, any version, to record video), or build it as explained below.

From then on the app tells you when a new version is out: a notice at the top of the window offers **Update** (it
downloads the new version, checks it and restarts the app, with a small window that shows how it is going) and
**What's new**. It waits while a race is on, and **Options → Check for new versions** turns it off. Only one copy of
the app opens at a time: opening it again brings the window that is already open to the front.

Coming from FPVDesktopWiFiReceiver, the app's former name? Your settings are carried over the first time; earlier
snapshots, recordings and logs stay in the folders with the old name.

## Feedback

Tried it? Please tell us, even if everything went fine. English or Spanish:

- [**Hardware report**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=hardware_report.yml):
  your adapter, OS and USB port, and whether it worked.
- [**Race day feedback**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=race_day_feedback.yml):
  how the channels, race tracking and race report went with real pilots.
- [**Measurement**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=measurement.yml):
  what the 5.8 GHz analyzer saw with your VTX (*Export... → Share measurement...*), to improve it.
- [**Bug report**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=bug_report.yml), with the log
  (*File → Open log folder*).
- Ideas and questions: [Discussions](https://github.com/Pwn3dP4nd4/FPV-PitScope/discussions).

## How this app uses kepyur and fpvDROID

```
FPV-PitScope/
├── src/                     Qt GUI: window, video, real backend and demo backend
│   ├── radio/               fpv::Radio: the radio (scan, watch, IQ recording), derived from kepyur's
│   └── kp_ext/              digital signal detector (HDZero; the others, experimental)
├── third_party/kepyur/      submodule -> github.com/gilankpam/kepyur  (UNMODIFIED)
│   └── third_party/wifi-sdr, libusb (submodules pinned by kepyur)
│       └── external/devourer
├── third_party/fpvdroid/    submodule -> github.com/Auburn/fpvDROID  (UNMODIFIED)
│   └── native/dsp           its analog and HDZero video decoders
├── web/radio/               fpv::Radio in the browser (WebUSB), for the web app, and its test page
│   └── third_party/wifi-sdr submodule, newer than kepyur's: it drops a late bank instead of restarting the stream
├── test/                    test benches; radio_sim.cpp: fpv::Radio without an adapter (recording)
├── compat/win32/            WinUSB on Windows (RAW_IO on the streaming endpoint)
├── scripts/                 build, dependency updates, MIPS binutils, Windows deployment
├── assets/                  logo (logo.svg) and generated icons (scripts/make-icons.sh)
├── translations/            UI translations (Spanish: FPV-PitScope_es.ts)
└── packaging/               Linux: udev rule and .desktop · Windows: .exe icon and version info
```

- The video decoders are those of [fpvDROID](https://github.com/Auburn/fpvDROID), which started from kepyur's:
  `native/dsp` (`FrontEnd`, `Psd`, `find_humps`, `check_video`, the channel table `kp::fpv_channels()`, and HDZero in
  `native/dsp/hdz`), plus the drawing of the HDZero OSD (`native/radio/osd_draw`), unmodified. Nothing else of
  fpvDROID is built, and its submodules are not needed.
- From kepyur we use wifi-sdr + devourer, which come as its submodules, with `add_subdirectory(third_party/kepyur/native)`.
  Its own `native/dsp` is not linked: it defines the same names as fpvDROID's.
- The radio is our own: `src/radio` (`fpv::Radio`, GPL-2.0-only) is derived from an earlier version of
  kepyur's `native/radio/radio.cpp` and sits directly on `wsdr::Receiver`, so changes to kepyur's radio do not
  arrive by updating the submodule. From there it keeps the analog part (stepped scan at 40 MS/s, watch with the
  decoder on another thread, 20 MS/s fallback, stream test, IQ recording) and adds, as plain code: scanning
  only the chosen channels (`set_scan_plan`), how the picture is drawn (`set_picture`), digital signals in the scan
  (`set_digital_scan`, detector in `src/kp_ext/digital_scan.cpp`) and stream gaps in the `.json` of IQ recordings.
  kepyur's `native/radio` is no longer built.
- `src/radio_backend.cpp` plays the part of `native/jni/kepyur_jni.cpp` on Android: it creates an `fpv::Radio`,
  requests the USB 2 → USB 3 switch (`wsdr::request_usb3`), opens the adapter and runs `scan()` / `watch()`.
  Frames (`kp::Frame`, RGBX 720×480/576) go to the window as a `QImage` instead of to a `Surface`; status is read
  from this app's own `Radio::status_json()`.
- The submodules are never modified. The little that still changes in kepyur is applied at build time to copies
  in the build folder, as text replacements listed in `cmake/kepyur_patches.cmake`: `rxdma` (unwedging the
  8822B RX DMA in wifi-sdr), `gapped` (gapped capture for the analyser, also in wifi-sdr) and `linksys` (the
  Linksys WUSB6300 V2 in wifi-sdr's adapter list). If upstream
  changes one of those lines, CMake stops with a message saying which.
- Without an adapter: `cmake --build build/msys2 --target radio_sim` and
  `KP_SIM_FILE=recording.cs16 build/msys2/radio_sim --scan [--digital]` (or `--watch MHZ`), which plays back a
  40 MS/s recording centred on 5770 MHz as if it were the adapter (kepyur's `sim_receiver.cpp`).
  `digital_scan_test --write` makes synthetic recordings.

## Updating the dependencies when the original repositories improve

```bash
scripts/update-deps.sh          # kepyur and fpvDROID -> latest main; wifi-sdr/devourer/libusb -> whatever kepyur pins
scripts/build.sh                # rebuild and test
git commit -am "deps: kepyur $(git -C third_party/kepyur rev-parse --short HEAD)"
```

`scripts/update-deps.sh --latest` also moves wifi-sdr and devourer to the latest version of their branches
(without waiting for kepyur to pin them; experimental). The GitHub CI (`.github/workflows/build.yml`) can also be
run by hand with the "update dependencies" option to check that the latest code still builds on Linux and
Windows, and it does so every Monday on its own.

## Building

First clone with the submodules (don't use `--recursive`: devourer pulls in GBs of reference drivers that are
not needed):

```bash
git clone https://github.com/Pwn3dP4nd4/FPV-PitScope.git
cd FPV-PitScope
scripts/update-deps.sh --init
```

### Linux (Debian/Ubuntu; Fedora/Arch also through `--deps`)

```bash
scripts/build.sh --deps         # installs Qt6, libusb, ffmpeg, binutils-mipsel-linux-gnu, xxd... and builds
build/release/FPV-PitScope
sudo cmake --install build/release   # optional: menu entry with icon + udev rule in /etc/udev/rules.d (reloads udev)
```

USB permissions (once), then unplug and replug the adapter:

```bash
sudo cp packaging/linux/60-kepyur.rules /etc/udev/rules.d/ && sudo udevadm control --reload && sudo udevadm trigger
```

The kernel driver `rtw88_8822bu` is detached automatically when the adapter is opened.

The menu bar (*File*, *View*, *Options*...) is always drawn inside the window, also on desktops
with a global menu on the top panel (KDE Plasma's *Global Menu*, as on Garuda): there Qt would otherwise move it to
the panel and the window would show no menu. `KP_GLOBAL_MENU=1` keeps the global menu.

Video recording (MP4) runs the distribution's `ffmpeg` program (installed by `--deps`), whatever its version: the
app does not link FFmpeg, so it also opens after the distribution updates FFmpeg. H.264 with libx264 or libopenh264,
or MPEG-4 if the distribution has no H.264 encoder. Without `ffmpeg` the *Record video* button is disabled. On Windows it uses Media Foundation, part of Windows: nothing to
install and no extra DLL in the zip (Windows "N" editions need Microsoft's *Media Feature Pack*).

### Windows 10/11

1. Install [MSYS2](https://www.msys2.org) (`winget install MSYS2.MSYS2`).
2. From PowerShell, in the repository folder:

   ```powershell
   .\scripts\build-windows.ps1 -Deps
   ```

   The first time it builds GNU binutils for `mipsel` (wifi-sdr assembles the program that runs inside the chip
   with them, and MSYS2 does not package them): 5-10 minutes, cached in `tools/`. Result: the portable folder
   `dist\FPV-PitScope\` with Qt and libusb included. **Open it by double-clicking
   `FPV-PitScope.exe`**, with no console or MSYS2; the folder can be copied to any Windows 10/11 x64
   PC. *File → Create desktop shortcut* adds an icon to open it. (`build\msys2\` only holds the intermediate build:
   its `.exe` has no DLLs next to it and does not open by double-clicking.)

   (Or from the *MSYS2 UCRT64* console: `scripts/build.sh --deps`, which also leaves the folder ready.)

   Without building: every published version (`git tag v0.2.0 && git push --tags`) leaves a Windows `.zip` in
   [Releases](https://github.com/Pwn3dP4nd4/FPV-PitScope/releases), and every push one in the
   *artifacts* of [Actions](https://github.com/Pwn3dP4nd4/FPV-PitScope/actions).

3. **WinUSB driver, once**: in the app, *File → Install adapter driver (WinUSB)…* (Windows asks for
   administrator permission), then unplug and replug the adapter. Without the app:
   `powershell -ExecutionPolicy Bypass -File driver\windows-driver.ps1` as administrator (in the repository,
   `scripts\windows-driver.ps1`). `-Status` shows which driver the adapter has, `-Uninstall` removes everything.

   Why not Zadig: Windows ships its own Realtek driver for this adapter (`netrtwlanu.inf`) and Zadig's WinUSB ties
   with it in rank and loses the tie on date (2012 against 2019), so Windows put the Realtek driver back **on every
   re-enumeration**: every replug and every USB 2 → USB 3 switch, which the app does on connect. This package
   (`packaging/windows/driver`) also matches the adapter's more specific ID (`USB\VID_0BDA&PID_B812&REV_0210`), so
   it ranks better than the Realtek one, and it carries a newer date for the other models. Tested: it survives
   replugs and USB 2/3 switches with no further steps, and the app reconnects by itself after unplugging the adapter.

   Windows only installs signed drivers, so the script creates a local code-signing certificate, signs the package,
   **deletes the private key** (the certificate cannot sign anything else) and adds the public certificate to the
   PC's *Trusted Root* and *Trusted Publishers* stores, as Zadig does. `-RemoveZadig` also deletes the copies Zadig
   leaves in the driver store (one per run). The adapter does not work as a normal WiFi card while it has WinUSB.

   Do not install UsbDk: while it is installed the USB 2 → USB 3 switch fails (see `docs/windows-usb.md`).

### Windows notes

- **WinUSB RAW_IO**: without it, WinUSB hands the bulk reads to the USB stack one at a time and the chip misses
  its deadline (`deadline: bank 0 ended ... us after due`) even at 20 MS/s. `compat/win32/winusb_raw_io.cpp`
  turns it on for the streaming endpoint (0x84) by wrapping `libusb_submit_transfer` at link time
  (`-Wl,--wrap`), without touching wifi-sdr. It needs libusb ≥ 1.0.30 (MSYS2's is). `KP_RAW_IO=0` turns it off
  (diagnostics).
- **20 MS/s by default when watching a channel** (selectable in the GUI or with `--rate 40`): 40 MS/s needs
  ~24,400 USB transfers/s, and on Windows deadline faults show up every few seconds (the app then falls back to
  20 MS/s on its own). The picture is the same: the RX filter passes ±10 MHz in both cases. Scanning does run
  at 40 MS/s (short captures) without problems.
- 8822B RX DMA lock-up on some USB 3 controllers (`no packet within timeout`): the stream restart turns the RX
  DMA off and on (`rxdma` patch in `cmake/kepyur_patches.cmake`) and the picture is back in 10-240 ms. After
  the 2nd and 4th fault in a row, wifi-sdr reopens the adapter by itself. If that fails, or it still gives up, the
  app closes and reopens the adapter and goes back to what it was doing (~10 s, at most once every 15 s).
- Tested with a BrosTrend AC1200 (`0bda:b812`) on USB 3, Windows 11: full 29-step scan at 40 MS/s with no
  faults; 2 minutes watching at 20 MS/s with 0 banks dropped and 0 restarts.

### Web version

Qt for WebAssembly (single-threaded) and Emscripten, at the versions listed at the top of `scripts/build-wasm.sh`;
then the page, manifest, icons and service worker in `dist/web`, and its offline test (Chromium or Chrome):

```bash
scripts/build-wasm.sh && scripts/build-web-radio.sh && scripts/package-web.sh
scripts/web-offline-test.py
python3 -m http.server -d dist/web 8000   # http://localhost:8000 in Chrome or Edge
```

The CI publishes it on GitHub Pages with each push to `main`.

## Usage

Open `FPV-PitScope.exe` (or the menu icon on Linux): it **connects the adapter by itself** and opens
on **5.8 GHz channels**. The first time you open **Video**, it goes back to the last channel you were watching, or
scans if there is none (not if you have already run an analysis). No command line needed.

The interface is available in **English and Spanish**: **Language** menu (*System default*, *English*,
*Español*). It changes at once, without restarting, and is remembered. By default it follows the system
language (Spanish on a Spanish Windows/Linux, English otherwise).

- **Connect adapter**, and the green plug (**Receivers**) in the sidebar, which connects or disconnects
  each receiver on its own (the chip takes ~5 s to start; if it was on USB 2 it is switched to USB 3 first). If the
  adapter is not found at startup, a bar at the top says so: plug it in and press *Connect adapter*.
- **Scan 5.8 GHz**: sweeps the A/B/E/F/R and L bands, lists the pilots and tunes the strongest one. The gear
  (⚙) next to it chooses which channels to scan: the full sweep is 29 steps of 20 MHz (~1.5-2 s on Windows) and
  one band alone is about 4. With **Also look for HDZero** (on by default), the channels where HDZero can be
  (R1-R8, L1-L8, E1, F1, F2, F4) turn purple: on those both are looked for, with a step centred on each one so the
  27 MHz HDZero signal is seen whole. The choice is remembered.
  Click a pilot to watch it, or pick a channel under **Channel**: one row per band (R, F, A, B, E, L) with its
  8 channels (hover one for its MHz), and **Analog** or **HDZero** above them. With HDZero only its channels can be
  picked (R, L, E1, F1, F2, F4); switching type while watching a channel watches the same channel with the other one.
  The channel being watched is highlighted in the colour of its type, blue analog and purple HDZero (all the
  possible ones while it is not known which). On a phone the bands are tabs, with the chosen band's channels below.
  **Right-click a channel → Pin** (or drag it onto the pilot list) to keep it at the top of the list, with its type
  (analog or HDZero as chosen): one click watches it. It is remembered; right-click its card to unpin it.
  The card of what is being watched is highlighted (border and ▶), whether it was clicked or tuned under **Channel**.
  Several bands have channels almost on the same frequency (R5 5806 / A4 5805 / B5 5809, R7 = F8...) and the
  measurement is off by 1-3 MHz, so the frequency alone can't tell which one it is: when several are within ±4 MHz
  all of them are shown (*R5/A4/B5*). **Right-click** the pilot to say which one is yours; it is remembered (also in
  the OSD, file names and the analyzer). Picking a channel under **Channel** counts too.
  If the analog picture stays locked for 5 s with the VTX **3 MHz or more** away from the tuned frequency (F4 and
  R5, say, are 6 MHz apart and one can lock on the other), a notice over the video says where it seems to be.
  A thermometer reminds you that a VTX can also drift that far when it overheats. **Tune** goes there; **Ignore**
  hides it until another frequency is tuned. It never retunes by itself.
  **Digital signals** are listed too, in italics: *HDZero* (27 MHz) and *HDZero narrow* (17 MHz, 540p60 mode) always; with **Options → Experimental mode** on,
  also other digital signals with their width (DJI, Walksnail...). Only
  HDZero ones get a channel name; the others show their MHz. Clicking an *HDZero* one shows its video (see [HDZero](#hdzero)); the others' can't be
  shown: they tell you which channels are taken and can be recorded.
- **Options → Developer mode** (off by default, remembered) shows the tools a normal user doesn't need:
  sample rate 40/20 MS/s and gain (AGC or fixed), **Record IQ 5 s** (saves
  `Documents/FPV-PitScope/rec-*.cs16` + `.json`, which kepyur's `kp_replay` can play back, and a
  `.sigmf-meta` to open it in inspectrum, GNU Radio or Universal Radio Hacker), *File → Open
  recordings folder* and the receiver's technical data under the buttons (chip, USB, lock, fps, dropped). Turning
  it off puts sample rate and gain back to their defaults (20 MS/s on Windows, 40 on Linux; AGC). Errors and the
  USB 2 warning are shown in both modes.
- **Snapshot** (key **S**): saves the current picture as PNG, as it is shown (shape of the *View* menu and
  cropped borders, without the OSD), in `Pictures/FPV-PitScope/fpv-YYYYMMDD-HHMMSS-R4.png`.
- **● Record video** (key **R**): records the decoded video to MP4 (H.264, 59.94 fps NTSC / 50 PAL, about
  60 MB per minute) in `Videos/FPV-PitScope/fpv-YYYYMMDD-HHMMSS-R4.mp4`; press again to stop. While
  recording the button turns red with the elapsed time and the video shows a blinking **● REC**, also in full
  screen. Every decoded frame is recorded, even if the screen skips one; if the signal is lost the recording keeps
  going and the time without picture is skipped. The MP4 is written in fragments of a fraction of a second: if
  the program is closed abruptly (crash, killed, power cut) only the last moment is lost, not the whole file. If
  writing fails or the disk is about to fill up, it stops at once and says why. Both folders can be changed in **File → Snapshots
  folder / Videos folder → Change...** and are remembered.
- **F**, double-click on the video or the button at its bottom right corner: full screen · **O**: OSD · **S**: snapshot
  · **R**: record video · **Page Down / Page Up**: watch the next / previous pilot of the list · **Esc**: leave full
  screen.
- In every section: **Ctrl+1 / Ctrl+2 / Ctrl+3** open 5.8 GHz channels, ELRS and Video; **F5** starts or stops
  the analysis of the analyzer on screen.
- **View** menu: picture shape 4:3 (analog standard), 16:9 (cameras in widescreen mode) or stretched to the
  window, and *Crop the borders* (on by default: hides 3 % per side, the dirty edges of the analog picture, as a TV
  does). Both are remembered. *Colour-blind friendly colours* (off by default, remembered): clean, some
  interference and busy in blue, yellow and red instead of green, yellow and red, and the channel marks of both
  analyzers also differ in shape (full, half, crossed out).
- **Options** menu: *Connect the adapter on startup* (on by default) and what to do when Video is first opened (*Go back to the
  last channel* or *Scan the bands*). *Developer mode*. **File** menu: snapshot, record video, snapshots/videos and log folders
  (IQ recordings in developer mode), desktop shortcut (Windows).
- Settings: Windows `%APPDATA%\FPV-PitScope\FPV-PitScope.ini`, Linux
  `~/.config/FPV-PitScope/FPV-PitScope.ini`.
- Log: Windows `%LOCALAPPDATA%\FPV-PitScope\FPV-PitScope.log`, Linux
  `~/.local/share/FPV-PitScope/FPV-PitScope.log`.

Command-line options (optional, for testing): `--demo` no hardware (colour bars) · `--auto` connect and scan ·
`--watch 5800` connect and watch that frequency · `--rate 20|40` sample rate when watching · `--fullscreen` start in full screen · `--no-connect` don't
connect on startup · `--lang en|es|system` interface language (saved) · `--verbose` debug log.

## 5.8 GHz analyzer (video)

**5.8 GHz channels**, in the sidebar (*Tools → 5.8 GHz analyzer (video)* in earlier versions, called *Channel analyzer* up to v0.12) recommends which channels to use when several pilots fly together. Each graph (spectrum and
waterfall) has a **Legend** button on the line above it, which shows what each colour and mark means on top of
that graph; a click on it, or the button again, closes it:

1. Choose the **bands** to analyse (A, B, E, F, R, L) and how many **analog** and **HDZero** pilots will fly (and
   whether the HDZero ones use narrow mode, about 17 MHz). The ▾ next to each band leaves out single channels
   (*R  Raceband (6/8)*): they are not recommended, and dropping the ones at either end shortens the sweep. Leaving out all of them
   unticks the band.
2. **Start analysis**: the adapter sweeps those bands continuously (no video meanwhile). Anything on the air is
   treated as taken, except pilots on a pinned channel (step 4): switch your other VTXs off or tick them in the
   **On the air** list (for that analysis only): their signal and sidebands do not count as interference. Your pilots
   and pinned channels stay in that list even when they are not seen (a green dot when on the air, a grey circle when
   not), and **+** adds one of your pilots before it is seen. With your channel pinned, losing your picture for a
   while or a weak reading does not make your channel look busy or invent WiFi networks next to it. An analog
   pilot more than 3 MHz from its channel gets a thermometer there and on the graph, where the gap from its channel
   is shaded: it may be on a nearby channel, or its VTX may be drifting because it is overheating.
3. The graph shows the average level over the noise floor, a thin line with the last sweep alone (what is there now: it
   leaves the average as soon as a VTX turns on or off), the strongest recent burst and the areas with bursty
   interference (5 GHz WiFi), the pilots already on the air (analog and HDZero) and each channel coloured (green
   clean, yellow some interference, red busy or noisy). Below, the **recommended** channels with their interference,
   the share of time with bursts and notes. It follows roughly the last minute of the band: what appears or leaves
   shows quickly. Under the graph, the **waterfall** keeps the strongest moment of each sweep, as tall as
   the time it took (newest on top, up to the last 6 minutes if the window is tall enough), so even
   short WiFi bursts show: when a VTX was switched on, one drifting as it warms up, the rhythm of a WiFi.
   **Max hold**, above the graph, keeps the highest level seen at each frequency
   (dashed line, and *max* under the mouse) to catch signals that come and go; it starts afresh when you turn it on
   or start the analysis. **Compare** keeps the average of that moment as a reference (dashed line) and marks what
   changes by 3 dB or more: filled, what has appeared; hatched, what has gone. The reference stays when you clear the
   graphs or start another analysis, to see before and after the pilots arrive. **Clear**, next to the analysis
   button, wipes the graphs and the average and sweeps again
   from scratch without stopping (not during a race). **Export...** saves what has been measured: the data as CSV
   (one row per frequency, in dB over the noise floor) or the graph as a PNG picture. Its **Share
   measurement...** option saves the measurement and what the app detected in one file, without pilot or WiFi names:
   **Save report...** asks where, and **Publish on GitHub...** opens the [form](#feedback) to send it to us, with the
   receiver and the pinned channels already filled in. The answer warns when the
   receiver is overloaded: the noise floor of the whole band rising since the start (a radio transmitting at high
   power next to the adapter, even outside 5.8 GHz) or a signal so strong near the adapter that it had to lower its
   gain there.
4. **Pin** the channels already given to pilots (tick box in the table, or right-click a channel mark): they are
   kept between analyses and the advice only picks the rest. Or choose a **heat** at the top (a saved one, or the one
   RotorHazard is running): it pins its channels, each with its pilot's name, and before the race the answer says which
   pilots would do better on another channel. During the race, **Race tracking** (*Race* tab)
   follows each pinned channel (SNR, dropouts, intruders, interference) and says which ones have a problem; when
   the race stops, it says which channel to give each pilot for the next race (*R3 → F3*) when another free channel
   would clearly be better, and *Apply* pins it (nobody is moved mid-race). It can start by itself when the
   pilots take off (*Start when the pilots are up*): before the race the table shows live who is on the air,
   who is missing and which unpinned signals could be theirs, on the wrong channel. It keeps a *History* (in the same tab) of its warnings, with a picture of each
   pilot's weak video and its dropouts, and which foreign signal is on a channel (analog, HDZero, DJI or WiFi, and at
   what frequency). After the race, the *Report...* button makes a web page or a PDF, as you choose, with a chart and a table to
   compare all the pilots and, for each one, an SNR chart, its
   weak-video episodes with their pictures and its dropouts, a thermometer on the pilots that flew off their channel
   (an overheating VTX drifts), the channel changes for the next race, and a day summary by channel. The report is
   saved by itself when each race stops (the gear next to *Report...* also saves it as a PDF, and the data, CSV and pictures).
   The folder button opens the reports saved before
   ([details](https://github.com/Pwn3dP4nd4/FPV-PitScope/wiki/Track-a-race#review-the-history)).

**Pilots and heats.** The pencil next to the heat selector opens the pilots, the heats and the channel each pilot
flies in each one. The race table, the advice, the history and the report then use the pilots' names. The app also
keeps, from one day to the next, how each named pilot did in each race and which channels went best for them
(*History...* in the same window).

### RotorHazard

With the [fpvpitscope-rotorhazard](https://github.com/Pwn3dP4nd4/fpvpitscope-rotorhazard) plugin installed in a
RotorHazard timer, the desktop app takes the pilots and channels of its current heat, and starts and stops the race
with it. In practice mode it pins the frequencies of the timer's nodes. Type the timer's address in the pilots and
heats window, press **Test connection** and choose *RotorHazard* as the heat. The plugin only reads: nothing changes
in RotorHazard. With version 0.2.0 of the plugin or later, the race report also shows each pilot's laps and how the
video was in each one. The web version cannot reach the timer (the browser blocks it). Tried with a simulated RotorHazard
4.5.2 and a real VTX (the laps, only with simulated signals), not yet with a real timer
([details](https://github.com/Pwn3dP4nd4/FPV-PitScope/wiki/Track-a-race#with-rotorhazard)).

How it measures: with a fixed gain, so every step of the sweep is on the same scale (if a nearby VTX clips a
step, that step is measured with 10 dB less and corrected). Each step is measured over its
own floor, but that floor may rise at most 2 dB over its neighbours' (the chip's changes slowly: ~8 dB from 5950 to
5640 MHz); a 40/80/160 MHz WiFi that fills a whole step raises its floor suddenly and still shows. For
every 156 kHz it keeps the average, the strongest burst and how much of the time it is 6 dB
over the floor, as a sliding average of the last seconds (15, 30, 60 or 120: **Remember**) (`src/radio/survey.cpp`, test bench: `survey_test`).

How it chooses: each channel is scored by the average interference within its width (analog 20 MHz, HDZero 27 or
17 MHz) plus the share of time intermittent signals (WiFi) hit it; a channel where a pilot already is is ruled out.
It also recognises **WiFi networks** (a channel of the WiFi grid that lights up in bursts across nearly all of its
~17 MHz) even while they are quiet: an AP with no traffic only sends beacons and barely touches the channel, but
as soon as someone uses that network it takes the channel over. Since a quiet AP is only caught now and then,
every network seen is **remembered for 5 minutes**. Each network adds according to its strongest burst (up to
6 dB) on the channels it covers and, while no traffic has been seen on it (its width is unknown), half that on the
rest of its block; with traffic, whatever it uses lights up and shows. Blocks follow the chosen **WiFi rules**
(Europe: no channels 144 or 169–177). The graph shows them as *WiFi 149* or *WiFi 100–112*. What it is based on:
[5.8 GHz analyzer](https://github.com/Pwn3dP4nd4/FPV-PitScope/wiki/Channel-analyzer), in the wiki.
Between the chosen ones it requires a minimum spacing (25 MHz between analog; with HDZero, edges must not touch),
penalises going under the ideal (37, 40 and 37 MHz), avoids 3rd-order intermodulation (2·f1 − f2 of two analog VTXs
on a chosen channel, HDZero too; other people's VTXs already on the air count as well, and the table says which two it
comes from), breaks ties with the mixes of three (f1 + f2 − f3) and, with a
clean band, spreads them as far as possible (4 pilots on Raceband: R1, R3, R6, R8). If they don't fit with safe
spacing, it says so. The maths is in `src/channel_advisor.cpp` (test bench: `channel_advisor_test`).

## ESP32-C5 board (pitscope-c5 firmware)

The 5.8 GHz analyzer can also measure with an **ESP32-C5** board instead of the adapter: it is the only receiver of
the web version, and the desktop app uses it too if it is plugged in when connecting, next to the adapter (each
analyzer then lets you choose the receiver). On the desktop up to four boards can be plugged in at once, and each
task takes a different one (for example, the video with one and the 5.8 GHz analyzer with another). With
**View → Mosaic** (key `M`) the video of every free receiver is shown at once: split screen with two, a mosaic with
more. The panel on the left controls the highlighted picture; click another one to control it (the others keep
watching their channel). Any ESP32-C5 board
with a **native USB** port and 2 MB of flash or more (the firmware is tested on ESP32-C5-DevKitC-1 type boards and on
the Seeed Studio XIAO ESP32-C5). It needs the
[pitscope-c5 firmware](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware) (GPL-3.0), this app's fork of the
[ESPsoup firmware](https://github.com/pit711/espsoup-firmware); ESPsoup works too, with the `SWEEP` command that the
app uses. The stock ESP-SDR firmware (the ESPARGOS browser installer) does not have it, and the app then says that the
board "does not have a compatible firmware".

With ESPsoup 0.7.0 or later (`DEMODFM`), the board also shows a pilot's **analog video, in black and white**
(experimental): it demodulates the FM on the chip and sends the picture lines over USB, 48 pixels per line (with more
the USB cannot carry all the lines), at about 25-30 pictures per second. With ESPsoup 0.7.1 (`VFMCOLOR`) it is in
**colour**: the board works out a coarse colour on some lines of each picture (16 values per line) and the app fills
in the rest, with 40 pixels per line so that the colour fits through the USB too. The gear on the picture (as on
YouTube) chooses **Sharp** (the default: 96 pixels per line, the OSD can be read, but only half of the lines fit, so
each line is refreshed every other picture) or **Smooth** (every line, 40-48 pixels), and **Colour** (the default) or **Black and white**. With the
[pitscope-c5 firmware](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware) (this app's fork of ESPsoup) the lines
arrive compressed and the board keeps up with more pixels: Smooth has 96 pixels per line with almost every line,
Sharp 128 with about four fifths of them. **Experimental:** on a board with an ESP32-P4 next to the C5 (Wireless-Tag
WTDKP4C5-S1, with that firmware on both chips, which the
[web installer](https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/#wtdkp4c5-s1) writes), Sharp has 256 pixels,
and there is a third choice, **Detailed**: the P4 decodes the video
itself, 526 pixels per line in full colour with every line. With NTSC video and the current firmware, about
30 pictures per second on Windows and in the browser, where they come in H.264, and about 18 on Linux, limited by
the board's USB.
Enough to recognise a channel
and a quad, not to fly with. *Scan* sweeps the band and shows the strongest pilot. The board does one thing at a
time: starting the
analyzer stops the video. In the desktop app, Video uses the adapter and, if it is not plugged in, the board; with both
connected, *Receiver* in Video chooses (watching with the board, the 5.8 GHz analyzer measures with the adapter
without stopping the video).

The **web version**, [pwn3dp4nd4.com/FPV-PitScope](https://pwn3dp4nd4.com/FPV-PitScope/), measures with the board from
the browser: Chrome or Edge on a computer (Web Serial), or Chrome on Android with the board on a USB-C OTG adapter
(WebUSB). On a small screen, such as a phone, the sections go in a bar at the bottom, the analyzer's settings are folded
above the chart, and the video's controls go above the picture. It can be installed as an app (the browser's *Install*
button) and, once loaded, works without a network. It also warns when there is a new version, keeps the screen on
while a board is open, keeps the race history after reloading the page and reconnects by itself when the board is
plugged back in. On a phone held sideways the analyzer keeps the spectrum in view and Video puts the picture next to
its controls; the button at the bottom right of the picture puts it in full screen (on Android, also turned
sideways). On Android the race report and the exported files are shared instead of downloaded. The board needs the
same firmware there too.

The web version also takes the **RTL8812BU adapter**, over WebUSB: *Adapter* in the bar at the top, and choose it in the
browser's list (the first time the page reloads once). On Windows it needs the same driver as the desktop app, and
only one program can use the adapter at a time. Tried in Chrome on Windows with the 5.8 GHz scan and analyzer; Android,
HDZero and the 2.4 GHz analyzer are not tried yet. It works at 20 MS/s, so a sweep takes longer than in the desktop app,
DJI signals are not listed and it does not record video.

To install it, once, the easy way: in Chrome or Edge on a computer, open the installer of the web version,
[pwn3dp4nd4.com/FPV-PitScope/c5-firmware](https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/) (in the app, **Help >
Install the ESP32-C5 firmware**), connect the board by its native USB port and press **Connect and install**: it can
download a backup of the whole flash first, checks the images before writing and has the board verify what it wrote.
Then go to step 3. The installer needs Web Serial, so it does not work in Chrome on Android: flash the board from a
computer (once is enough).

For the **Wireless-Tag WTDKP4C5-S1** (version 1V3, module N16R32X), choose it under *Board* in the same page and connect
it by USB-C J1. The first time the ESP32-C5 also needs a serial adapter on its UART (J7), and the page says when. From
then on both chips are updated through the USB-C alone; if the new firmware of the C5 does not answer, the board goes
back to the one it had.

Or with esptool, for a board with only an ESP32-C5:

1. Download the files of the [latest release](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware/releases/latest)
   (`bootloader.bin`, `partition-table.bin`, `pitscope-c5-firmware-*-esp32c5.bin` and `flash_args`) into one folder.
2. Connect the board by its native USB port (not the UART bridge), install esptool (`pip install esptool`) and, in
   that folder, back up what the board has and write the firmware (`PORT`: `/dev/ttyACM0` on Linux, `COM5` or the
   like on Windows):

   ```sh
   python -m esptool --chip esp32c5 -p PORT read-flash 0 ALL backup.bin
   python -m esptool --chip esp32c5 -p PORT -b 921600 write-flash @flash_args
   ```

3. Unplug and plug the board back in, and press **Connect ESP32-C5**. On Linux, your user must be able to open the
   port (group `dialout`, or `uucp` on Arch). In the browser (Chrome or Edge on a computer, Chrome on Android), the
   first time it asks which board to use.

## 2.4 GHz analyzer (ELRS)

**ELRS 2.4 GHz**, in the sidebar, sweeps 2402–2482 MHz nonstop with the same adapter (the RTL8812BU is dual
band) and shows how busy the band is for an ExpressLRS 2.4 GHz link: the spectrum, the WiFi networks on channels
1–13 (with traffic or only beacons), other emissions (short hopping bursts such as Bluetooth or other pilots'
radios, signals that never stop such as a 2.4 GHz analog video sender, and anything very strong close by) and the
**80 ELRS channels** (2400.4–2479.4 MHz) coloured clean / busy at times / busy often. No video is shown while it runs,
and it cannot run at the same time as the 5.8 GHz analyzer (starting one stops the other). With **Stop when the result
is steady** (on by default) it stops by itself once the verdict and the suggestions have not changed for 15 s (after at
least 30 s and a full average), and after 2 minutes in any case.

ELRS hops over all 80 channels and none can be left out, so instead of channels it suggests **how to set up ELRS**
for what it measured, according to what you fly (racing, freestyle, long range), your firmware's regulatory
domain (ISM2G4 / CE_LBT) and **how many other ELRS pilots** will fly at the same time: packet rate (LoRa rather than
FLRC when there is interference; DVDA D500/D250), Gemini, Dynamic Power, telemetry ratio, what to do about nearby WiFi
(including ELRS's own WiFi on the TX, receiver and backpack), antennas, and when 900 MHz is worth it. For the modes
that fit what you fly it shows a table with an **estimate of the packets lost**: what was measured plus, with other
pilots, how often one of their packets lands on the same channel at the same moment as yours (from each mode's time on
air; an upper bound, since the stronger packet usually still gets through). Modes, time on air, sensitivities, DVDA
repeats and the rest come from the ExpressLRS documentation and source (`common.cpp`, `FHSS.cpp`, `LBT.cpp`).
The verdict comes first. Below it, a highlighted card says **what to set in the radio's ExpressLRS Lua script**, with the names and values of
its menu: Packet Rate, Telem Ratio, Antenna Mode (when Gemini helps), Max Power and Dynamic. The names are those of
SX1280 modules in ELRS 3.5.3 and 4.1.0. Max Power is this app's starting point, not an ELRS recommendation: keep to
your legal limit. The explanations and the table of modes are under **Why, and more advice**, collapsed at first.
It measures where the adapter is, not on the drone; the two lowest ELRS channels (2400.4 and 2401.4 MHz) are outside
the range it measures (2402–2482 MHz). The logic is in `src/elrs_advisor.cpp` (test bench: `elrs_advisor_test`).

## HDZero

HDZero is a **digital** video system (OFDM about 27 MHz wide, with Divimath's own codec, not publicly
documented). This program decodes it with **fpvDROID's decoder** (`native/dsp/hdz`), an improved version of kepyur's.
The **scan** and the **5.8 GHz analyzer** always look for digital signals. HDZero ones are always listed; the others
(DJI...) only with **Options → Experimental mode** on (off by default, remembered). What it does:

1. **Finds it when scanning.** It looks for wide, flat blocks in the spectrum (what an OFDM signal looks like) that
   are there all the time (HDZero transmits continuously; WiFi comes in bursts). By width and frequency they are
   marked *HDZero* (22-31 MHz centred on an HDZero channel: R1-R8, E1, F1, F2, F4, L1-L8), *HDZero narrow* (14-22
   MHz on an HDZero channel) or another digital signal. *DJI* (10, 20 or 40 MHz mode: about 9, 18 or 36 MHz wide) is
   told apart by its frame, which repeats every 2.5 ms. Each scan step sees ±16.5 MHz and steps are 20 MHz apart,
   so a 27 MHz signal hardly ever fits in one: when a step sees it cut by one edge and the previous step by the
   other, the two are joined (a 40 MHz DJI may take three steps, all of them with its frame). After a scan the
   strongest **analog** pilot is tuned, never a digital one.
2. **Shows its video**: click an *HDZero* pilot, or pick **HDZero** and its channel under **Channel** (no scan
   needed). It is tuned on its channel's frequency, always at **40 MS/s** (its
   27 MHz do not fit in 20, so it needs a USB 3 port), with antenna A only. The VTX's mode is found by itself:
   720p60 and 960x720p60 (960 × 720 at 60 frames/s), 540p90, 540p90 crop and 540p60, the narrow one (720 × 536), and
   1080p30 (1440 × 1080). In a mode it cannot decode (720p50, 720p30, 1080p24) it says so instead of showing noise.
   The **OSD** is drawn as the HDZero goggles do, with their Betaflight font; it is part of snapshots and recordings.
   Blocks received badly keep the picture before for a moment instead of flashing, and a short loss of samples no
   longer costs a picture. The gain is fixed: the one chosen in developer mode or, on
   AGC, it follows the signal level (`src/radio/hdz_gain.h`, from 12 dB). Windows' USB makes the chip finish some
   banks late or cut them short at 40 MS/s, and each one used to restart the stream: wifi-sdr now delivers them
   instead (since kepyur 2c27910, wifi-sdr 7619def; the missing parts as zeros), in any continuous 40 MS/s stream,
   analog and the analyser included. **Measured** with this app's earlier version of the same idea (2026-12-02, one
   PC, adapter on the chipset's USB controller, 20 s per test): 3 % of the samples and 66 restarts without it, 99 %
   and none with it; one HDZero VTX on R1 at 3 m and 25 mW: 299 pictures in 5 s (59 per second), EVM −24 dB, the damaged
   ones where the late banks were. With upstream's version, in this app (2026-12-23, R1 at 720p60): about a minute at
   60 per second, EVM −26 dB, with no restarts. Snapshots and MP4 recording work
   at the mode's size and rate. If no picture comes, the signal may be too strong: 60 cm away at 200 mW it never
   showed a picture.
3. **Records its signal** for analysis: in developer mode, **Record IQ 5 s** while watching it (or watching its
   frequency at **40 MS/s**: at 20 MS/s, the Windows default, only part of the 27 MHz fits). The
   `.json` lists the stream gaps (`gaps`, `gap_at`: the file sample after each one) and the `.sigmf-meta` marks them
   as discontinuities, with the signal annotated. At 40 MS/s that is 160 MB per second.

Known limits of the video: tested with **one VTX, on R1, on one PC**, at 720p60, about a minute at a time. The other
modes have only been tested with a synthetic transmitter. The
scattered coloured specks of earlier versions are fewer, not gone: in a recording of R1, about 21 blocks a picture
jump, against 136 before; in one of R2 more are left. On this PC's other USB controller (the CPU's),
an earlier test at 40 MS/s had about 2 "no packet" stalls a second, which delivering late banks does not cover; that day
other tests also had them until the adapter was replugged, so the port may not be the cause. One thread decodes at
about 1.7 × real time on a Ryzen 7 3800X; a slower PC may drop pictures.

Known limits of the detector: it has been tested with synthetic signals (`test/digital_scan_test.cpp`: continuous 27
and 17 MHz OFDM, bursty WiFi, analog FM with bars and with a busy picture), and with one real HDZero VTX (R1 and
R7, 2026-12-03); the thresholds may need tuning with more real captures. **Detection of 10 and 40 MHz DJI is experimental**: the DJI frame was
measured with a real VTX in 20 MHz mode only, and those two modes are tested with synthetic signals that assume the
same frame (with the skirts and ripple measured on a close 20 MHz one). 60 MHz (O4) is not detected. With WiFi close
to it, a 20 MHz DJI may be listed with the wrong width and centre, so free channels may look taken. This also affects
the 5.8 GHz analyzer with experimental mode off. In artificial mixes of real DJI and WiFi recordings it came out too
narrow (about 8-11 MHz, centre 2-4 MHz off) or too wide (about 22-34 MHz, centre 2-8 MHz off in the cases checked).
The WiFi was incomplete, and one of its two recordings also had a 2.5 ms rhythm of unknown origin (the same period as
the DJI frame), so this does not show how often it happens. A 10 MHz DJI with strong multipath (ripple that
repeats every 6 MHz or so) is missed: it looks as uneven as analog FM. With strong multipath a 40 MHz DJI may also be
missed, depending on where the scan steps fall. Two 20 MHz DJI side by side (O4 channels 1 and 2) came out as
one of 40 MHz in none of the synthetic tests, but depending on where the scan steps fall one of them, or both, may be
missed. A 17 MHz signal from another system centred on an HDZero channel
would be marked *HDZero narrow*. A channel selection that does not centre a step on the HDZero channel (e.g. the
whole F band), or L1 at the end of the sweep, may miss it.

```bash
cmake --build build/release --target digital_scan_test && build/release/digital_scan_test
```

**Responsible use:** receive only your own equipment, or other pilots' with their permission. Recording or sharing
someone else's video without permission may breach their privacy or the confidentiality of communications.

## Logo

`assets/logo.svg` (the analyser with one peak per pilot on air). After changing it, `scripts/make-icons.sh` regenerates
`assets/icons/app-*.png` and `app.ico` (it needs the Qt SVG module only for that; the program doesn't).

## Translations

UI texts are written in English in the code (`tr()`); the Spanish translation is
`translations/FPV-PitScope_es.ts` and is compiled into the executable. After changing texts, update the
`.ts` files with `cmake --build build/release --target update_translations` (`build/msys2` on Windows) and translate the new entries with Qt
Linguist (or any editor). Another language: add `translations/FPV-PitScope_<code>.ts` to
`KP_TS_FILES` in `CMakeLists.txt` and an entry in the Language menu (`src/main_window_build.cpp`, `src/i18n.cpp`).
Building needs Qt Linguist (`lrelease`): MSYS2 `qt6-tools`, Debian/Ubuntu `qt6-tools-dev qt6-l10n-tools`; without
it the program builds in English only.

## Credits

FPV-PitScope owes a lot to other free projects:

- [kepyur](https://github.com/gilankpam/kepyur), by gilankpam: the starting point of the radio, and the original
  analog and HDZero video decoders.
- [fpvDROID](https://github.com/Auburn/fpvDROID), by Auburn, forked from kepyur: the improved version of those decoders
  that this app uses, and the drawing of the HDZero OSD.
- [Play RX](https://github.com/scerstt/PlayRX), by scerstt: the smooth lines of the analog video, which came through
  fpvDROID.
- [hdzero-goggle](https://github.com/hd-zero/hdzero-goggle), by The HDZero Goggle Project: the font and the layout of
  the HDZero OSD.
- [wifi-sdr](https://github.com/gilankpam/wifi-sdr) (gilankpam), [devourer](https://github.com/snokvist/devourer)
  (snokvist) and [libusb](https://libusb.info): they turn the WiFi adapter into a receiver.
- [ESPsoup](https://github.com/pit711/espsoup-firmware), by pit711: the firmware that the ESP32-C5 board's
  pitscope-c5 comes from.
- [esptool-js](https://github.com/espressif/esptool-js), by Espressif: the web page that installs that firmware uses it.
- [Qt](https://www.qt.io), for the interface, and [FFmpeg](https://ffmpeg.org), for video recording on Linux.

## License

GPL-2.0 (like kepyur, fpvDROID and wifi-sdr, which is GPL-2.0-only).
