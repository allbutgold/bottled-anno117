#!/usr/bin/env python3 -I
"""Anno 117 graphics and window settings, tuned for a MacBook Pro 14" M3 Pro (18 GB) on CrossOver + D3DMetal 4.

Defaults:
- Borderless window filling the main display below the menu bar. On the 14" MacBook Pro that is
  3024x1890 at y=74: the game itself moves its window there (below the 37 pt menu bar around the notch).
- FSR Performance upscaling: renders at half resolution (DLSS/MetalFX can't run: no NGX context)
- Medium detail, high textures, ray tracing off, VSync on, capped at 30 fps

The game rewrites engine.ini when it exits, so this refuses to run while the game is open.
engine.ini is backed up first; the 5 newest backups are kept.

  ./apply-settings.py                 apply the defaults
  ./apply-settings.py --fps 40        another frame cap (0 = uncapped)
  ./apply-settings.py --top 64        another distance from the top of the screen, in pixels
  ./apply-settings.py --dry-run       only show what would be written
"""
import argparse, ctypes, json, os, subprocess, sys, tempfile, time
from pathlib import Path

INI = Path.home() / "Documents/Anno 117 - Pax Romana/config/engine.ini"
KEEP_BACKUPS = 5
FALLBACK = (3024, 1964, True)   # 14" MacBook Pro in Retina mode


def main_display():
    """Pixel size of the main display's current mode, and whether it's the built-in screen."""
    try:
        cg = ctypes.CDLL("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics")
        cg.CGMainDisplayID.restype = ctypes.c_uint32
        cg.CGDisplayIsBuiltin.restype = ctypes.c_uint32
        cg.CGDisplayIsBuiltin.argtypes = [ctypes.c_uint32]
        cg.CGDisplayCopyDisplayMode.restype = ctypes.c_void_p
        cg.CGDisplayCopyDisplayMode.argtypes = [ctypes.c_uint32]
        for f in ("CGDisplayModeGetPixelWidth", "CGDisplayModeGetPixelHeight"):
            getattr(cg, f).restype = ctypes.c_size_t
            getattr(cg, f).argtypes = [ctypes.c_void_p]
        cg.CGDisplayModeRelease.argtypes = [ctypes.c_void_p]
        d = cg.CGMainDisplayID()
        m = cg.CGDisplayCopyDisplayMode(d)
        if not m:
            return FALLBACK
        w, h = cg.CGDisplayModeGetPixelWidth(m), cg.CGDisplayModeGetPixelHeight(m)
        cg.CGDisplayModeRelease(m)
        return (w, h, bool(cg.CGDisplayIsBuiltin(d))) if w and h else FALLBACK
    except (OSError, AttributeError):
        return FALLBACK


screen_w, screen_h, builtin = main_display()

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("--fps", type=int, default=30, help="frame cap, 0 = no cap (default 30)")
ap.add_argument("--top", type=int, default=74 if builtin else 0,
                help="pixels kept free at the top for the menu bar and notch (default: 74 on the built-in screen)")
ap.add_argument("--fsr", type=int, default=1, choices=range(0, 5),
                help="FSR mode as stored in engine.ini (default 1 = Performance)")
ap.add_argument("--dry-run", action="store_true", help="only show what would be written")
a = ap.parse_args()

if subprocess.run(["pgrep", "-f", r"^[A-Za-z]:[\\/].*Anno117\.exe"], capture_output=True).returncode == 0:
    sys.exit("Close Anno 117 first: it overwrites engine.ini when it exits.")
if not INI.exists():
    sys.exit(f"{INI} not found. Start the game once so it creates it.")
if not 0 <= a.top < screen_h // 2:
    sys.exit(f"--top must be between 0 and {screen_h // 2 - 1}")

cfg = json.loads(INI.read_text())
before = json.dumps(cfg, sort_keys=True)

r = cfg["RenderEngine"]
r["QualitySetting"] = "Custom"
r["Custom"].update({
    "Texture": 2,       # High: 18 GB unified memory has room
    "Lighting": 1, "Shadow": 1, "Water": 1, "Terrain": 1,   # Medium
    "Object": 1,        # Medium: the biggest FPS cost
    "ViewDistance": 1,  # Medium
    "Raytracing": 0,    # Off
    "AA": 0,            # the upscaler does anti-aliasing
})
r["Upscaling"].update({"Upscaling": 3, "FSR": a.fsr})   # 3 = FSR
r["FrameGen"].update({"FrameGeneration": 0, "Reflex": 0, "AntiLag": 0, "XeLL": 0})
r["EnableHDR"] = False

cfg["Window"].update({
    "FullscreenType": 0, "NoWindowFrame": True, "MaximizedWindow": False,   # borderless window, not fullscreen
    "ScreenXPos": 0, "ScreenYPos": a.top, "ScreenXSize": screen_w, "ScreenYSize": screen_h - a.top,
    "VSync": 1, "EnableMaxFps": a.fps > 0, "MaxFPS": a.fps if a.fps > 0 else cfg["Window"].get("MaxFPS", 60),
})

w = cfg["Window"]
summary = (f"{w['ScreenXSize']}x{w['ScreenYSize']} at y={w['ScreenYPos']} on the "
           f"{'built-in' if builtin else 'external'} {screen_w}x{screen_h} screen, FSR mode {a.fsr}, "
           f"{'cap ' + str(a.fps) + ' fps' if a.fps else 'no fps cap'}")
if a.dry_run:
    print("would apply:", summary)
    sys.exit(0)
if json.dumps(cfg, sort_keys=True) == before:
    print("engine.ini already has these settings:", summary)
    sys.exit(0)

backup = INI.with_name(f"engine.ini.bak-{time.strftime('%Y%m%d-%H%M%S')}")
backup.write_bytes(INI.read_bytes())
for old in sorted(INI.parent.glob("engine.ini.bak-[0-9]*"), key=lambda p: p.stat().st_mtime)[:-KEEP_BACKUPS]:
    old.unlink()

# Write to a temporary file and swap it in, so an interruption can't leave a half-written engine.ini.
fd, tmp = tempfile.mkstemp(dir=INI.parent, prefix=".engine.ini.")
with os.fdopen(fd, "w") as f:
    json.dump(cfg, f, indent=8)   # the game's own formatting
    f.write("\n")
os.replace(tmp, INI)
print("applied:", summary)
