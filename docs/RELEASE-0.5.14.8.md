# Secret of the Stars 0.5.14.8

Native 0.5.14 / Companion 0.4.1. Windows setup works without installing anything.

## Windows: download, choose your ROM, play

- **The Windows ZIP now brings everything setup needs.** 0.5.14.7 asked for Git, Python, Rust, CMake, Ninja and
  Clang. That was a mistake. Now: extract the ZIP, open **Secret of the Stars Companion.exe**, choose your ROM,
  run **Game setup**, play.
- Setup took 9 minutes on the PC it was tested on. Slower PCs take longer. It runs once per version.
- Download **secret-of-the-stars-companion-0.5.14.8-windows-x64.zip**, not "Source code".

## Fixes by [g8x0](https://github.com/g8x0)

- **F7, F8, F11 and F12 do what the launcher shows**: checkpoint menu, Rewind and fullscreen.
- Resume and game updates work again after a Resume that failed.
- Save backups from before a game update can be restored.
- A switch for the starting shop discount. It keeps RetroAchievements off while it is on.
- A save restore that fails half-way puts your saves back as they were, and numpad keys can be assigned.

## Launcher

- RecompLauncher's Play opens the Companion in Big Picture mode too.
- Windows: text is no longer cut off when Windows' display scaling is above 100%.

## Updating

Close the Companion and extract the new ZIP **over your old folder**, replacing the files. Your saves and settings
are in its `local` folder and stay. If your game is already built, it does not need to be built again.
RecompLauncher updates by itself.

The Linux AppImage has the same launcher fixes. It has **not been run on a Linux PC** by us, so reports help. Android
stays at preview 18.

The packages contain no ROM, generated game code or game binary.
