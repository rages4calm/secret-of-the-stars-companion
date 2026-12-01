# Secret of the Stars 0.5.14.4

Native 0.5.14 / Companion 0.3.9. A smoother-running build and RecompLauncher
support. Nothing about how the game plays has changed.

## Faster frames with widescreen and HD menus on

- Widescreen no longer copies all 64 KB of video memory on every screen line or
  the whole picture state on every widened line. It copies once per frame, and
  again only when the game changes video memory mid-frame.
- With HD menu frames on, the 4x picture is built only while a menu is on
  screen. Other frames are drawn at 2x or 1x and the graphics card scales them,
  which looks the same.
- Loading a checkpoint or stepping through rewind no longer re-hashes the
  1.5 MB ROM about six times. It is hashed once per run.

Measured on copied scenes with the frame limit off, against 0.5.14.3: about
10-25% less time per frame across field, town, dungeon, battle and title
scenes, and 61 checkpoint loads in a row went from 6.4-7.2 s to 4.7-5.1 s.
Every frame without HD menu art was pixel-identical to 0.5.14.3, and the
widescreen line-by-line acceptance record was identical. Results on other PCs
will differ; this does not promise 60 FPS on every machine. The native code's
own safety check still runs once after each load.

## HD menu frames now appear in towns and houses

The optional rounded HD menu frame art never showed in towns and houses: its
check refused a mosaic setting those scenes leave on with no visible effect.
It now refuses only a real mosaic block size. Title, battle and Original View
behaviour are unchanged.

## RecompLauncher

The package includes `recomplauncher.json`. In RecompLauncher, pick your clean
USA ROM and it runs the same local build as the Setup page (the tools in
BUILDING.md are still required), then Play opens the Companion. The Companion
also accepts `--recomplauncher-prepare --rom <path>` for that headless step.

The package is still ROM-free authored source plus the Companion launcher. No
ROM, generated game code or game binary is included.
