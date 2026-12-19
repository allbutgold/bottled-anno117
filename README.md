<p align="center">
  <img src=".github/banner.svg" alt="Bottled: Anno 117: Pax Romana on Apple Silicon Macs with CrossOver" width="100%">
</p>

<p align="center">
  <img alt="Status: playable" src="https://img.shields.io/badge/status-playable-2ea44f">
  <img alt="CrossOver 25.1" src="https://img.shields.io/badge/CrossOver-25.1-c0392b">
  <img alt="Apple Silicon" src="https://img.shields.io/badge/Mac-Apple%20Silicon-555555?logo=apple">
  <img alt="D3DMetal 4" src="https://img.shields.io/badge/D3DMetal-4.0-e9b44c">
  <img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-blue">
</p>

<p align="center">
  <b>Play Anno 117: Pax Romana (Ubisoft Connect) on an Apple Silicon Mac with CrossOver 25.1.</b><br>
  No CrossOver upgrade needed. Two double-clicks once it's set up.
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> ·
  <a href="#playing">Playing</a> ·
  <a href="#what-it-fixes">What it fixes</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#commands">Commands</a> ·
  <a href="#security-and-privacy">Security</a>
</p>

---

## At a glance

| | |
|---|---|
| **Works** | Campaigns, the benchmark, cloud saves, borderless window below the notch |
| **Tested on** | MacBook Pro 14" M3 Pro (18 GB), macOS 26.7, CrossOver 25.1.1, Game Porting Toolkit 4.0 beta 3, Ubisoft Connect 175.4 |
| **Performance** | ~28 fps average against a 30 fps cap at 3024×1890 with FSR Performance |
| **Setup time** | About 10 minutes, mostly downloads |
| **Undo** | `./uninstall.sh --all` puts everything back |

## Quick start

### Before you start

- [ ] A CrossOver bottle (Windows 10 64-bit, Graphics **D3DMetal**) named `Ubisoft Connect-2`, with Ubisoft Connect and Anno 117 installed in it. Another name works too, see [Commands](#commands).
- [ ] Apple's [Game Porting Toolkit](https://developer.apple.com/games/game-porting-toolkit/) `.dmg` (4.0 beta 3) in your **Downloads** folder. It needs a free Apple Developer account; Apple's files aren't included here. Keep the file: every CrossOver update needs it again.
- [ ] The MinGW compiler, which builds the two small DLLs from source: `brew install mingw-w64`

### 1. Get this folder

```bash
git clone https://github.com/allbutgold/bottled-anno117.git ~/bottled-anno117
```

Keep it somewhere permanent: you'll use it again after updates.

### 2. Set up

Quit the game and Ubisoft Connect, then double-click **Repair after update.command**. It sets everything up and ends with a checklist that should say OK everywhere.

### 3. Play

Double-click **Start Anno 117.command**. Starting the game from CrossOver works too.

> [!TIP]
> Downloaded the folder as a ZIP instead of with `git`? macOS then blocks double-clicking the `.command` files. Right-click one, choose **Open**, then **Open** again. That's needed once per file.

## Playing

- **Start**: *Start Anno 117.command* (or `./launch.sh`). It clears stuck Ubisoft Connect processes first, which otherwise swallow the start.
- **After a game or CrossOver update**: double-click *Repair after update.command* (or `./setup.sh`).
  - A **game update** may put back the original `amd_ags_x64.dll`, which brings back the black screen.
  - A **CrossOver update** puts back its own D3DMetal, so loading hangs again. This needs the toolkit `.dmg` in Downloads.
  - A **newer Game Porting Toolkit**: put it in Downloads; the newest one is used. Apple doesn't sign the `.dmg`, so the script compares its checksum with the version tested here and asks before using an unknown one.
- **Options**: `./options.sh` lists them; `./options.sh NAME on` or `off` changes one.

| Option | Default | Effect |
|---|---|---|
| `msync` | on | MSync thread synchronisation in Wine: less CPU overhead in big late-game cities |
| `metal4` | off | Experimental Metal 4 backend in D3DMetal (default only from macOS 27) |
| `noclip` | off | Let the pointer leave the game window |
| `keepdialog` | off | Show the "Outdated graphics driver" dialog instead of clicking OK |
| `debug` | off | Log every frame the game shows (troubleshooting only) |
| `offline` | off | Start Ubisoft Connect offline; a game update needs one online start first |
| `cloudsaves` | on | Ubisoft Connect cloud save sync |

<details>
<summary>Where options are stored</summary>

Most are variables in the bottle's `cxbottle.conf` and apply the next time the game starts. `offline` is stored there too, as `ANNO_CONNECT_OFFLINE`, but works only when you start the game with *Start Anno 117.command* or `./launch.sh`: Connect treats its own offline setting as a one-time switch, so `launch.sh` sets it again before every start. `cloudsaves` is Connect's own setting in its `settings.yaml`; `options.sh` closes Connect before changing it, because Connect rewrites that file when it quits.
</details>

## What it fixes

| Symptom | Cause | Fix |
|---|---|---|
| Ubisoft Connect spins forever, the game never appears | The game imports `GameInput.dll`; the bundled redist only installs `GameInputRedist.dll` | Copied to `system32/GameInput.dll` |
| Ubisoft Connect closes just before the game starts (since 8 December 2026) | Connect needs Windows' `icu.dll`, which Wine 10 doesn't have | A small `icu.dll` built from `icu_shim.c`, see [How it works](#how-it-works) |
| Crash `c0000409` at startup | The game requires AVX, which Rosetta hides by default | `ROSETTA_ADVERTISE_AVX=1` in the bottle |
| "Outdated graphics driver!" dialog blocks startup | D3DMetal's fake NVIDIA driver version is older than the game wants | The proxy DLL clicks OK for you |
| Black screen, nothing is ever drawn | The game only creates *composition* swapchains, which D3DMetal doesn't display | The proxy DLL redirects them to ordinary window swapchains |
| Hang while loading a campaign or the benchmark | Bug in D3DMetal 2.1/3.0 (texture-to-buffer copy deadlock) | D3DMetal 4.0 from Apple's Game Porting Toolkit |
| "Streamline" error, the game quits (since game update 3.0) | NVIDIA Streamline refuses to load on a non-NVIDIA GPU | `D3DM_VENDOR_ID=0x10DE`: D3DMetal reports an NVIDIA GPU |
| Resolution stuck at 1512×982 | Wine renders in macOS points, not pixels | Retina mode in the Wine Mac driver |
| The notch covers the top of the game | Full screen uses the whole panel, notch included | Borderless window below the menu bar (`apply-settings.py`) |
| The pointer slides into the macOS menu bar | Nothing keeps it in a borderless window | The proxy DLL confines the pointer while the game has focus |

DLSS and MetalFX upscaling don't work (the game finds no NGX context), so FSR is used.

## Performance

On an M3 Pro the game is GPU-bound (the benchmark reports *GPU-bound 100%*), so graphics settings matter most. A 30 fps cap keeps it smooth and the Mac cooler.

`./apply-settings.py` writes these recommended settings (changes you make in the game's menu are kept too):

- **Window**: borderless, filling the screen below the menu bar (3024×1890 at y = 74 on the 14" MacBook Pro; another display gets its own size)
- **Frame rate**: VSync on, 30 fps cap
- **Upscaling**: FSR Performance (renders at half resolution)
- **Detail**: textures High; lighting, shadows, water, terrain, objects and view distance Medium; ray tracing, HDR and frame generation off

> [!TIP]
> Want more fps? Lower `Object` and `ViewDistance` in `apply-settings.py`, or try `./apply-settings.py --fps 0` (no cap). To compare, run the game's benchmark, then `./check.sh`: it shows the last result. Play plugged in, with Low Power Mode off.

The strip beside the notch shows your desktop wallpaper (macOS's *Scale to fit below built-in camera* isn't available for Wine programs). A black wallpaper hides it.

## Troubleshooting

Start with `./check.sh`: it checks every piece and tells you how to fix what's missing.

<details>
<summary><b>Nothing happens when I start the game</b></summary>

Use *Start Anno 117.command* or `./launch.sh`: they clear a stuck `upc.exe` first.
</details>

<details>
<summary><b>Ubisoft Connect closes when I press Play, before the splash screen</b></summary>

Quit Ubisoft Connect, run *Repair after update.command* (or `./install.sh`), then start the game again. Since 8 December 2026 Connect needs an `icu.dll`, which this setup adds.

The signs: Connect may show *Synchronizing your Achievements with the cloud* and then close. The DLL log shows a single `ags proxy loaded` line and no `agsInitialize`, Connect's `launcher_log.txt` stops soon after `Starting game session`, and a new report appears in `drive_c/ProgramData/Ubisoft/Ubisoft Game Launcher/crashes/`.
</details>

<details>
<summary><b>The game quits at once with the offline option on</b></summary>

If Connect's `launcher_log.txt` says `Unable to activate game`, a game update needs one start online: run `./options.sh offline off` and start the game.
</details>

<details>
<summary><b>Black screen</b></summary>

Run `./check.sh`. In the DLL log, look for `CreateSwapChainForComposition hit`, then `CreateSwapChainForHwnd (STRETCH) -> 0x00000000`. If the proxy DLL is missing (after a game update), run *Repair after update.command*.
</details>

<details>
<summary><b>Freezes that started after turning on MSync</b></summary>

`./options.sh msync off`
</details>

<details>
<summary><b>The screen goes black after changing the display mode in the game's options</b></summary>

Restart the game.
</details>

<details>
<summary><b>Where are the logs?</b></summary>

The DLL writes `drive_c/windows/temp/ags_shim_own.log` in the bottle (reset past 1 MB); the game writes to `~/Documents/Anno 117 - Pax Romana/log/`. `./check.sh` prints both paths. Before you share a log, see [Security and privacy](#security-and-privacy).
</details>

Still stuck? [Open an issue](../../issues/new/choose) with the output of `./check.sh`.

## Commands

Run these in Terminal from this folder. For a bottle with another name, put `BOTTLE="Name"` in front of any of them.

| Command | What it does |
|---|---|
| `./setup.sh` | Everything at once: D3DMetal 4 if missing, then `install.sh`, then `check.sh`. Same as *Repair after update.command* |
| `./launch.sh` | Starts the game through Ubisoft Connect, clearing stuck launcher processes first. Same as *Start Anno 117.command* |
| `./launch.sh stop` | Closes the game, Ubisoft Connect and all Wine processes of this bottle. Quit the game from its menu first, or unsaved progress is lost |
| `./check.sh` | Read-only status of every piece, the options, the window size and the last benchmark |
| `./options.sh` | Lists optional settings; `./options.sh NAME on` or `off` changes one |
| `./apply-settings.py` | Writes graphics and window settings to `engine.ini`. Options: `--fps N` (0 = no cap), `--top PX`, `--fsr MODE`, `--dry-run` |
| `./install.sh` | Installs the proxy DLL (building it if the source changed), `GameInput.dll`, `icu.dll`, the bottle variables and Retina mode |
| `./swap-d3dmetal.sh` | Installs D3DMetal 4 into CrossOver from the newest toolkit `.dmg` in Downloads; `restore` puts CrossOver's own back |
| `./uninstall.sh` | Puts the game's original DLL back; `--all` also removes `icu.dll` and the bottle variables and restores CrossOver's D3DMetal |
| `./build.sh` | Compiles `ags_proxy.c` into `amd_ags_x64.dll` and `icu_shim.c` into `icu.dll` |

Backups go to `~/anno117-shim-backup/`: the game's original AGS DLL, the original `cxbottle.conf`, and CrossOver's own D3DMetal.

## Security and privacy

- **Offline and unprivileged**: the scripts need no network access and no administrator password, and don't touch the game's DRM or anti-cheat. The proxy DLL only changes how the game opens its window, plus the mouse and dialog conveniences; `icu.dll` only answers time zone questions.
- **Built from source**: no prebuilt DLL is included. `build.sh` compiles both from `ags_proxy.c` and `icu_shim.c` on your Mac, so you can read exactly what runs.
- **What changes**: the game folder (`amd_ags_x64.dll`, with the original kept as `amd_ags_orig.dll`), the bottle's `system32` (`GameInput.dll`, `nvngx.dll`, `nvapi64.dll`) and `syswow64` (`icu.dll`), `cxbottle.conf`, one registry value (`RetinaMode`), and the `apple_gptk` folder inside CrossOver.app. Everything has a backup or an undo command.
- **Verified downloads**: the toolkit `.dmg` is checked against a known SHA-256 before anything is copied into CrossOver.
- **Careful process handling**: stopping and checking processes matches only the Windows programs of this bottle, never other Mac programs or other bottles.
- **Hardened proxy DLL**: it loads the original AGS by its full path, never keeps memory writable and executable at once, makes its patched function tables read-only, and is built with ASLR and DEP.
- **CrossOver's signature**: replacing files inside CrossOver.app breaks the app's code signature, so macOS can no longer detect later changes to it. After the checksum check, `swap-d3dmetal.sh` also removes the download quarantine flag from the `apple_gptk` folder it replaced. `./swap-d3dmetal.sh restore` puts CrossOver's own files back; a CrossOver update does too.
- **Your privacy**: logs hold your user name, computer name and similar. Before sharing one, run `python3 -I tools/privacy_check.py FILE` (add `--fix` to mask those details). Contributors can turn the same check on for commits: `git config core.hooksPath .githooks`.

## How it works

<details>
<summary>The proxy DLL, step by step</summary>

The game loads AMD's `amd_ags_x64.dll` from its own folder. The proxy takes that file's place:

- The original DLL is kept as `amd_ags_orig.dll`. Every AGS function is forwarded to it through `ags_proxy.def`, except `agsInitialize`, which is wrapped to start a helper thread.
- When the DLL loads, before the game's code runs, it hooks `CreateDXGIFactory`, `CreateDXGIFactory1` and `CreateDXGIFactory2`. It patches both the game exe's import table and `dxgi.dll`'s export table, so code that calls `GetProcAddress` later, such as Streamline, also gets the hooks. The export table needs small jump stubs within 2 GB of `dxgi.dll`; they are written first and only then made executable.
- D3DMetal's function tables live in memory that Wine can't make writable. So every DXGI factory the game creates gets a private, read-only copy of its table with slot 24, `CreateSwapChainForComposition`, replaced.
- The replacement calls `CreateSwapChainForHwnd` on the game's main window (`AlphaMode IGNORE`, `Scaling STRETCH`). The SDR swapchain gets the game window; HDR probe swapchains get hidden windows so they can't take it over.
- The helper thread clicks OK on the *Outdated graphics driver!* dialog (matched by its English title) until the game creates its first swapchain. It also confines the pointer to the game window 4 times a second while the game is in front, and releases it when you switch away (Cmd-Tab).

Variables the DLL reads (set them with `./options.sh`, or by hand in `cxbottle.conf` under `[EnvironmentVariables]`): `ANNO_SHIM_DEBUG`, `ANNO_SHIM_NOCLIP`, `ANNO_SHIM_KEEPDIALOG`, and `ANNO_SHIM_HDR=1`, which gives the game window to the HDR swapchain instead of the SDR one.
</details>

<details>
<summary>Why Ubisoft Connect needs icu.dll</summary>

Microsoft's C++ runtime loads `icu.dll`, part of Windows 10 and later, for time zone data and throws an exception when it's missing. Since 8 December 2026 Ubisoft Connect runs into this while it loads achievement timestamps, and the uncaught exception closes it. Wine 10, which CrossOver 25 is based on, has no `icu.dll` ([Wine bug 53354](https://bugs.winehq.org/show_bug.cgi?id=53354)).

`icu_shim.c` provides the 13 time zone functions the [runtime loads](https://github.com/microsoft/STL/blob/main/stl/src/tzdb.cpp), plus one that older versions may use. It isn't a full ICU. It reads macOS's own time zone files in `/usr/share/zoneinfo`, so it stays current with macOS updates, opens no network connections and writes nothing. Only a 32-bit version is installed, because Ubisoft Connect is a 32-bit program. `install.sh` never replaces an `icu.dll` that isn't this one.
</details>

## Uninstall

```bash
./uninstall.sh --all
```

This puts the game's original DLL and CrossOver's own D3DMetal back and removes `icu.dll` and the bottle variables this setup added.

## Status (December 2026)

- Game Porting Toolkit 4.0 beta 3 is the newest D3DMetal; CrossOver 25.1 ships 2.1.
- Ubisoft Connect 175.4 is tested, online. Since 8 December 2026 it needs the `icu.dll` from this setup.
- Game patch 3.0.1 (18 November 2026) is tested, and the game starts with the 12 December update. After the next patch, run *Repair after update*.
- CodeWeavers rates Anno 117 *Runs Well* on CrossOver 26.3 (a paid upgrade); with it, parts of this setup may become unnecessary.

## More Bottled games

| | |
|---|---|
| [**bottled-bannerlord**](https://github.com/allbutgold/bottled-bannerlord) | Mount & Blade II: Bannerlord on CrossOver: fixes for the startup crash and the Load Game freeze, plus a large-battle preset |

Found a fix for another game? Ideas and reports are welcome in [Issues](../../issues).

## Credits

The overall approach was informed by the README of [maxhenkentech/anno117-mac-crossover](https://github.com/maxhenkentech/anno117-mac-crossover). All code here was written independently.

## License

MIT, see [LICENSE](LICENSE). It covers the code and documentation in this repository. Apple's Game Porting Toolkit, AMD's AGS library, Ubisoft Connect and the game's own files are not included and stay under their owners' terms.
