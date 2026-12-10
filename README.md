# Anno 117: Pax Romana on a Mac with CrossOver

Scripts and a small proxy DLL that get **Anno 117: Pax Romana** (Ubisoft Connect version) running
in **CrossOver 25.1** on Apple Silicon, without buying a CrossOver upgrade.

Tested in December 2026 on a MacBook Pro 14" (M3 Pro, 18 GB, macOS 26.7) with CrossOver 25.1.1,
Apple's Game Porting Toolkit 4.0 beta 3 and game version 3.0.1. Campaigns and the benchmark run.
The benchmark averages about 28 fps against a 30 fps cap at 3024×1890 with FSR Performance.

## Quick start

You need:

- A CrossOver bottle (Windows 10 64-bit, graphics set to **D3DMetal**) named `Ubisoft Connect-2`,
  with Ubisoft Connect and Anno 117 installed in it. For another name, see [Commands](#commands).
- The [Game Porting Toolkit](https://developer.apple.com/games/game-porting-toolkit/) `.dmg` (4.0 beta 3) in your
  Downloads folder. It needs a free Apple Developer account, and Apple's files aren't included here. Keep the file:
  every CrossOver update needs it again.
- The MinGW compiler, to build the DLL: `brew install mingw-w64`

Get this folder and keep it somewhere permanent:

```bash
git clone https://github.com/allbutgold/anno117-crossover-mac.git ~/anno117-crossover-mac
```

Then, in Finder:

1. Quit the game and Ubisoft Connect.
2. Double-click **Repair after update.command**. It sets everything up and ends with a list of checks that should all say OK.
   Do this again after every game or CrossOver update.
3. Double-click **Start Anno 117.command** to play. Starting the game from CrossOver works too.

If you downloaded the folder as a ZIP instead of with `git`, macOS blocks double-clicking the `.command` files.
Right-click one, choose **Open**, then **Open** again; that's needed only once per file.

## What goes wrong and how each problem is fixed

| Symptom | Cause | Fix |
|---|---|---|
| Ubisoft Connect spins forever, game never appears | The game imports `GameInput.dll`; the bundled redist only installs `GameInputRedist.dll` | `install.sh` copies it to `system32/GameInput.dll` |
| Crash `c0000409` at startup | The game requires AVX, which Rosetta hides by default | `ROSETTA_ADVERTISE_AVX=1` in the bottle |
| "Outdated graphics driver!" dialog blocks startup until you click OK | D3DMetal's fake NVIDIA driver version is older than the game wants | Proxy DLL clicks OK automatically |
| Black screen, nothing is ever drawn | The game only creates *composition* swapchains (`CreateSwapChainForComposition`), which D3DMetal does not display | Proxy DLL redirects them to ordinary window swapchains |
| Hang while loading a campaign or the benchmark | Bug in D3DMetal 2.1/3.0 (texture-to-buffer copy deadlock) | D3DMetal 4.0 from Apple's Game Porting Toolkit (`swap-d3dmetal.sh`) |
| "Streamline" error, game quits (since game update 3.0) | NVIDIA Streamline refuses to load on a non-NVIDIA GPU | `D3DM_VENDOR_ID=0x10DE` makes D3DMetal report an NVIDIA GPU |
| Resolution stuck at 1512×982 | Wine renders at macOS "points", not pixels | `RetinaMode=y` in the Wine Mac driver registry key |
| Notch covers the top of the game | Full screen uses the whole panel, notch included | Borderless window below the menu bar (`apply-settings.py`) |
| Pointer slides into the macOS menu bar | Nothing keeps it in a borderless window | Proxy DLL confines the pointer to the game window while it has focus |

DLSS and MetalFX upscaling don't work: the game finds no NGX context. FSR is used instead.

## Performance

On the M3 Pro the game is limited by the GPU: the benchmark reports *GPU-bound 100%*. So graphics settings
matter most, and the 30 fps cap keeps it smooth and the Mac cooler.

- **Settings**: `apply-settings.py` writes the recommended ones (below). Changes made in the game's own options menu are kept too.
- **MSync** (on): cheaper thread synchronisation in Wine. It lowers CPU overhead, which helps the simulation in big late-game
  cities. Other Anno 117 players on Mac use it too. If you ever see new freezes, turn it off with `./options.sh msync off`.
- **Metal 4** (off, experimental): D3DMetal 4 can translate DirectX 12 to Apple's newer Metal 4. It's the default only from
  macOS 27; on macOS 26 the game starts and runs with it, but it wasn't benchmarked here and other games have crashed with it.
  To try it: `./options.sh metal4 on`, run the benchmark, and compare. Turn it off again with `./options.sh metal4 off`.
- **Power**: play plugged in, and keep Low Power Mode off (System Settings > Battery). `check.sh` warns when it's on.

To compare settings, run the game's built-in benchmark, then `./check.sh`: it shows the last result.

### Recommended settings (M3 Pro)

- Borderless window filling the screen below the menu bar: 3024×1890 at y = 74 on the 14" MacBook Pro
  (the game moves its window there by itself). On another display the script uses that display's size.
- VSync on, 30 fps cap
- FSR Performance upscaling (renders at half resolution)
- Textures High; lighting, shadows, water, terrain, objects and view distance Medium; ray tracing, HDR and frame generation off

For more fps, lower `Object` and `ViewDistance` in `apply-settings.py`, or try `./apply-settings.py --fps 0` (no cap).
The game rewrites `engine.ini` when it exits, so the script refuses to run while the game is open.

The strip beside the notch shows your desktop wallpaper: macOS's *Scale to fit below built-in camera* option isn't
available for Wine programs. A black wallpaper hides it.

## Commands

Run these in Terminal from this folder. For a bottle with another name, put `BOTTLE="Name"` in front of any of them.

| Command | What it does |
|---|---|
| `./setup.sh` | Everything at once: D3DMetal 4 if missing, then `install.sh`, then `check.sh`. Same as *Repair after update.command* |
| `./launch.sh` | Starts the game through Ubisoft Connect. Clears stuck launcher processes first (a stale `upc.exe` swallows the start request). Same as *Start Anno 117.command* |
| `./launch.sh stop` | Closes the game, Ubisoft Connect and all Wine processes of this bottle. Quit the game from its menu first, or unsaved progress is lost |
| `./check.sh` | Read-only status of every piece, the options, the window size and the last benchmark |
| `./options.sh` | Lists optional settings; `./options.sh NAME on` or `off` changes one (see below) |
| `./apply-settings.py` | Writes graphics and window settings to `engine.ini`. Options: `--fps N` (0 = no cap), `--top PX`, `--fsr MODE`, `--dry-run` |
| `./install.sh` | Installs the proxy DLL (building it if the source changed), `GameInput.dll`, the bottle variables and Retina mode |
| `./swap-d3dmetal.sh` | Installs D3DMetal 4 into CrossOver from the newest toolkit `.dmg` in Downloads; `restore` puts CrossOver's own back |
| `./uninstall.sh` | Puts the game's original DLL back; `--all` also removes the bottle variables and restores CrossOver's D3DMetal |
| `./build.sh` | Compiles `ags_proxy.c` into `amd_ags_x64.dll` |

Backups go to `~/anno117-shim-backup/`: the game's original AGS DLL, the original `cxbottle.conf`, and CrossOver's own D3DMetal.

### Options

| Option | Default | Effect |
|---|---|---|
| `msync` | on | MSync thread synchronisation in Wine |
| `metal4` | off | Experimental Metal 4 backend in D3DMetal |
| `noclip` | off | Let the pointer leave the game window |
| `keepdialog` | off | Show the "Outdated graphics driver" dialog instead of clicking OK |
| `debug` | off | Log every frame the game shows (troubleshooting only) |
| `offline` | off | Start Ubisoft Connect in offline mode (see Troubleshooting) |
| `cloudsaves` | on | Ubisoft Connect cloud save sync |

Most are stored as variables in the bottle's `cxbottle.conf` and apply the next time the game starts. `offline` is stored
there too, as `ANNO_CONNECT_OFFLINE`, but it works only when you start the game with *Start Anno 117.command* or
`./launch.sh`: Connect treats its own offline setting as a one-time switch and turns it back off after one start, so
`launch.sh` sets it again before every start. `cloudsaves` is Connect's own setting in its `settings.yaml`; `options.sh`
closes Connect before changing it, because Connect rewrites that file when it quits.

## After an update

Double-click **Repair after update.command**, or run `./setup.sh`. What it fixes:

- **Game update**: Ubisoft may put back the original `amd_ags_x64.dll`, which brings back the black screen.
- **CrossOver update**: CrossOver puts back its own D3DMetal, so loading hangs again. This needs the toolkit `.dmg` in Downloads.
- **Newer Game Porting Toolkit**: download it into Downloads; the script picks the newest one. Because Apple doesn't sign the
  `.dmg`, the script compares its checksum with the version tested here. For a new version it asks before using it.

## Security: what this changes on your Mac

- The scripts work offline, need no administrator password, and don't touch the game's DRM or anti-cheat.
  The DLL changes only how the game opens its window and the two mouse and dialog conveniences.
- Files changed: the game folder (`amd_ags_x64.dll`, plus the original kept as `amd_ags_orig.dll`), the bottle's
  `system32` (`GameInput.dll`, `nvngx.dll`, `nvapi64.dll`), `cxbottle.conf`, one registry value (`RetinaMode`), and
  the `apple_gptk` folder inside CrossOver.app. Everything has a backup or an undo command.
- The toolkit `.dmg` is checked against a known SHA-256 before anything is copied into CrossOver.
- Stopping and checking processes only matches the Windows programs of this bottle, never other Mac programs or other bottles.
- The DLL loads the original AGS by its full path, never keeps memory writable and executable at once, makes its patched
  function tables read-only, and is built with ASLR and DEP.
- No prebuilt DLL is included: `build.sh` compiles it from `ags_proxy.c` on your Mac, so you can read what runs.
- Replacing files inside CrossOver.app breaks the app's code signature, so macOS can no longer detect later changes to
  it. After the checksum check, `swap-d3dmetal.sh` also removes the download quarantine flag from the `apple_gptk`
  folder it replaced. `./swap-d3dmetal.sh restore` puts CrossOver's own files back; a CrossOver update does too.
- Logs stay on your Mac. They hold your user name, computer name and similar: before sharing one, run
  `python3 -I tools/privacy_check.py FILE` (or `--fix` to mask those details). If you contribute, turn on the same
  check for commits with `git config core.hooksPath .githooks`.

## Troubleshooting

- **Nothing happens on launch**: use *Start Anno 117.command* or `./launch.sh`; they clear a stuck `upc.exe` first.
- **Black screen**: run `./check.sh`. In the DLL log, look for `CreateSwapChainForComposition hit`, then `CreateSwapChainForHwnd (STRETCH) -> 0x00000000`.
- **Ubisoft Connect crashes when you press Play, before the splash screen** (seen from 8 December 2026): the game log in
  Documents gets no new file, the DLL log shows a single `ags proxy loaded` line and no `agsInitialize`, and Connect's
  `launcher_log.txt` ends at `Starting game session`. Connect itself crashes there (a crash report appears in
  `drive_c/ProgramData/Ubisoft/Ubisoft Game Launcher/crashes/`). Game settings, cloud saves and the activation cache are not
  the cause, and nothing on the Mac changed, so the trigger is most likely on Ubisoft's side. Fix: `./options.sh offline on`, then start the game with
  *Start Anno 117.command* or `./launch.sh`. Offline, the game starts normally; achievements, cloud saves and online features are unavailable. Try
  `./options.sh offline off` now and then to see whether Ubisoft fixed it. Connect occasionally needs to go online to renew
  the game's activation. `./check.sh` points this out after a crash.
- **Freezes that started after setting up MSync**: `./options.sh msync off`.
- **Screen goes black after changing the display mode in the game's options**: restart the game.
- **Logs**: the DLL writes `drive_c/windows/temp/ags_shim_own.log` in the bottle (reset past 1 MB);
  the game writes to `~/Documents/Anno 117 - Pax Romana/log/`. `./check.sh` prints both paths.

## How the proxy DLL works

The game loads AMD's `amd_ags_x64.dll` from its own folder. The proxy takes that file's place:

- The original DLL is kept as `amd_ags_orig.dll`. Every AGS function is forwarded to it through `ags_proxy.def`, except
  `agsInitialize`, which is wrapped to start a helper thread.
- When the DLL loads, before the game's code runs, it hooks `CreateDXGIFactory`, `CreateDXGIFactory1` and
  `CreateDXGIFactory2`. It patches both the game exe's import table and `dxgi.dll`'s export table, so code that calls
  `GetProcAddress` later, such as Streamline, also gets the hooks. The export table needs small jump stubs within 2 GB
  of `dxgi.dll`; they are written first and only then made executable (never writable and executable at once).
- D3DMetal's function tables live in memory that Wine can't make writable. So every DXGI factory the game creates gets a
  private, read-only copy of its table with slot 24, `CreateSwapChainForComposition`, replaced.
- The replacement calls `CreateSwapChainForHwnd` on the game's main window (`AlphaMode IGNORE`, `Scaling STRETCH`).
  The SDR swapchain gets the game window; HDR probe swapchains get hidden windows so they can't take it over.
- The helper thread clicks OK on the *Outdated graphics driver!* dialog (matched by its English title) until the game
  creates its first swapchain. It also confines the pointer to the game window 4 times a second while the game is in
  front, calling `ClipCursor` only when the area changed, and releases it when you switch away (Cmd-Tab).

Variables the DLL reads (set them with `./options.sh`, or by hand in `cxbottle.conf` under `[EnvironmentVariables]`):
`ANNO_SHIM_DEBUG`, `ANNO_SHIM_NOCLIP`, `ANNO_SHIM_KEEPDIALOG`, and `ANNO_SHIM_HDR=1`, which gives the game window to the
HDR swapchain instead of the SDR one.

## Uninstall

```bash
./uninstall.sh --all
```

This puts the game's original DLL and CrossOver's own D3DMetal back and removes the bottle variables this setup added.

## Status (December 2026)

- Game Porting Toolkit 4.0 beta 3 is the newest D3DMetal; CrossOver 25.1 ships 2.1.
- Since 8 December 2026, Ubisoft Connect 175.2 crashes in this bottle when it starts the game while online; play with
  `./options.sh offline on` until that changes (see Troubleshooting).
- Game patch 3.0.1 (18 November 2026) is tested. A December patch is announced; run *Repair after update* after it.
- CodeWeavers rates Anno 117 *Runs Well* on CrossOver 26.3 (a paid upgrade); with it, parts of this setup may become unnecessary.

## Credits

The overall approach was informed by the README of
[maxhenkentech/anno117-mac-crossover](https://github.com/maxhenkentech/anno117-mac-crossover).
All code here was written independently.

## License

MIT, see [LICENSE](LICENSE). It covers the code and documentation in this repository. Apple's Game Porting Toolkit,
AMD's AGS library, Ubisoft Connect and the game's own files are not included and stay under their owners' terms.
