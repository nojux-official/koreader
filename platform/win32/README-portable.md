# KOReader for Windows

A portable build of [KOReader](https://koreader.rocks), the document reader,
for 64-bit Windows 7 and newer. Nothing needs to be installed: all of the
runtime dependencies are already in this folder.

## Launching

Any of these starts the reader. Use the first one unless you want to see log
output in a console.

| Entry point | What it does |
| --- | --- |
| `koreader.exe` | Windowed launcher. No console window, carries the KOReader icon, forwards file arguments, and restarts the app when it asks to. Double-click it, or drag an ebook onto it. |
| `koreader.cmd` | Same thing in a console, so you can read the log. Pass files as arguments: `koreader.cmd book.epub` |
| `start.bat` | Convenience wrapper that just calls `koreader.cmd`. |

The launcher sets the working directory to this folder and puts this folder and
its `libs` subdirectory on `PATH`, which is where the bundled DLLs and helper
executables are found. Starting `luajit.exe reader.lua` by hand therefore only
works when `PATH` includes both directories:

```cmd
cd /d "C:\path\to\koreader"
set "PATH=%CD%;%CD%\libs;%PATH%"
luajit.exe reader.lua
```

## Where your settings live

By default everything KOReader writes — `settings/`, `cache/`,
`settings.reader.lua`, your bookmarks and highlights — stays inside this folder.
That is the portable behaviour: copy the folder to a USB stick and your
configuration travels with it.

Two things change that:

* An `installed.flag` file in this folder. The NSIS installer writes it when you
  tick the *"Store my library and settings in my user profile"* component, and
  the reader then uses `%APPDATA%\koreader` instead. Delete the file to go back
  to portable mode. It is not present in the plain zip.
* A `KO_HOME` environment variable, which always wins. Set it to any writable
  directory to keep your data somewhere else entirely:

  ```cmd
  set "KO_HOME=D:\MyReaderData"
  koreader.cmd
  ```

## Moving or removing

Just delete the folder. If you installed with the installer, use *Uninstall* in
the Start Menu entry or in Windows' *Add or remove programs*; that leaves your
settings alone. To also discard them, tick the data component in the uninstaller,
or delete `%APPDATA%\koreader`.

## Known limitations of this port

The Windows build is a straight port of the Linux/Kindle application, so
features that depend on a Unix process model or on e-ink device drivers are not
available yet.

* **Things that run external programs fail.** KOReader's `util.execute()` is
  built on `fork()`, which does not exist on Windows. Concretely: dictionary
  lookups through the bundled `sdcv.exe`, opening archives through
  `unpack.exe`, and the Calibre / FTP / SSH / network-share plugins do not work.
  Reading files you already have in the library is unaffected.
* **No over-the-air updates**, and no Wi-Fi management (there is nothing to
  manage — Windows handles the network). Update by downloading a new build and
  copying it over this folder, keeping `settings/`.
* **No e-ink or hardware-key drivers.** On a PC the reader draws to the window
  like any other application; page turns come from the mouse, touch, or the
  keyboard.
* The first start after copying the folder is slow while the font and metadata
  caches are built. Later starts are quick.
* A `libtls-33.dll` message in the log is harmless; that library is not used on
  Windows.

## Command-line and environment reference

| Variable | Effect |
| --- | --- |
| `KO_HOME` | Directory for settings, cache and dictionary data. Overrides `installed.flag` and the portable default. |
| `KOREADER_DIR` | Set by `koreader.cmd` to the folder it lives in. |
| `SDL_VIDEODRIVER` / `SDL_AUDIODRIVER` | Standard SDL overrides. Set both to `dummy` to start headless, which is how you can confirm an install works without touching the display or audio stack. |
| `KO_RTL` | When set, forces a right-to-left layout (for testing Arabic/Hebrew). |

Exit code 85 means "restart in place" (used after a configuration change); the
launchers loop on it, so a normal quit still returns 0.
