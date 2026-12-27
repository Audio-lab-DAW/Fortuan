# The Windows installer (Fortuan-Windows-Setup.exe)

Made with Inno Setup 6.7 from the same folder the update zip carries, so an installed copy and an unzipped one hold the
same files and the app's own updater works on both.

| File | What it is |
| --- | --- |
| `fortuan.iss` | The installer: one page with the folder, two tick boxes and Install |
| `make_installer.ps1` | Unpacks the zip, fetches Inno Setup at a fixed version and checksum, compiles |
| `test_installer.ps1` | Installs without a window, looks at the PC, runs the installed program's own check, installs over it, removes it. `-Shots` saves pictures of the real pages and checks that nothing in them lies on top of something else |
| `make_art.py`, `signs.json`, `art/` | The pictures: the cartouche between real hieroglyphs (Noto Sans Egyptian Hieroglyphs, OFL) and one dinosaur. Also draws the corner picture of the Mac installer |
| `install.ps1` | One line for PowerShell: `irm .../install.ps1 \| iex`. `tools/native-app/fill_lines.py` writes the version and checksum into it for each release |

Rules it keeps:

- **Just for the user who installs** (`%LOCALAPPDATA%\Programs\Fortuan`): Windows never asks for an administrator, and
  the app may write in its own folder, which the updater needs. `/ALLUSERS` on the command line installs for everyone.
- **`AppId` never changes.** Windows knows the installed copy by it; a new installer replaces the old copy through it.
- **Uninstall removes the whole folder**, also what updates added, so the installer only takes a new or empty folder, or one that holds
  Fortuan already. It asks one question with a tick box for the settings (`/SETTINGS` without a window). Songs, unsaved
  work, song backups, templates and presets always stay, although they lie in the same settings folder.
- **The shown name is a define** (`/DAppName`). The program file is still `Fortuan Native.exe`: the updater starts it by
  that name, so renaming it is a change to the app, not to the installer.
- **Songs open with a double-click** (`.421`, ProgID `Fortuan.Song`). The app takes the path as its first argument
  (`songArgument` in `platform/win/main_win.cpp`); a copy that is open already gets it through `WM_COPYDATA`, so two
  copies never share the sound card.
- Without a window: `Fortuan-Windows-Setup.exe /VERYSILENT /SUPPRESSMSGBOXES`, with `/DESKTOP=0 /SONGS=0` for no shortcut and no songs.

The workflow `Downloads` makes it from each published build's own zip, tries it, and puts it on the release; the
workflow `Installers` does the same from the newest published zip, without the upload, when these files change.

Not done yet: the version in the Apps list stays the installed one after the app updates itself.
