# OpenNotepad

<img src="resources/app.png" alt="OpenNotepad icon" width="64">

A native Windows text reader and editor with a dark theme and a full-window text area.

![OpenNotepad in reading mode](docs/images/preview.png)

[Empty editor](docs/images/editor.png) · [Settings](docs/images/settings.png)

## Install

**[Download OpenNotepad for Windows](https://github.com/eolobinhooooooooooooooohhoooooo/OpenNotepad/releases)**

Download **OpenNotepad-Setup.exe** from a release, select Install, and launch **OpenNotepad (Notepad)** from Start. Searching for **notepad** can find this shortcut after Windows indexes it. The installer picks the right build automatically. No .NET, extra runtime downloads, account, or administrator access required under normal Windows policies.

OpenNotepad starts without default-app prompts. **File > Default apps** opens the optional guide to recommended text formats (`.txt`, `.text`, `.log`, `.md`, `.markdown`), current Windows defaults, and optional configuration formats. CSV/TSV are marked as better suited to a spreadsheet; website and email links are not claimed. **Open Windows settings** opens the official confirmation page. Windows may require choosing each extension separately; the app and installer never force or silently change associations.

Targets Windows 10 and 11 on x86, x64, and ARM64 where applicable. See [tested compatibility and current limits](docs/compatibility.md). Unsigned releases may trigger Windows SmartScreen.

To verify a download, compare this output with the matching entry in **SHA256SUMS.txt** from the same release:

```powershell
Get-FileHash .\OpenNotepad-Setup.exe -Algorithm SHA256
```

## Features

- Read-only reading mode, always-on-top, find/replace, and drag-and-drop.
- Autosave with local draft recovery after a crash, plus protection against external edits.
- Full-width text with adjustable font, text size, and line spacing.
- All Windows-installed font families, automatic font-list refresh, and a Windows font-installation shortcut.
- Optional smooth mouse-wheel scrolling, with native precision input and respect for Windows animation preferences.
- App-themed confirmations and errors with safe keyboard defaults; Windows file pickers remain native.
- Quiet inline search/replacement results and status feedback instead of routine confirmation popups.
- UTF-8, UTF-16, and Windows-1252 with encoding and line-ending controls.
- Local preferences, clearable recent files, and saved reading positions. No ads, telemetry, cloud, or AI.

Opens `.txt`, `.md`, `.log`, `.csv`, and other plain-text files. Markdown is shown as text; PDF, Word, and other binary document formats are not supported.

Imports are checked for exact text preservation. If Windows' editor would rewrite a character, OpenNotepad refuses the import and keeps your current note and original file unchanged.

## Build

Install Visual Studio 2022 Build Tools with the C++ workload and CMake. From a shell with CMake on PATH:

```powershell
cmake --preset x64
cmake --build --preset x64
ctest --preset x64
.\build\x64\Release\OpenNotepad.exe
```

See [contributing](CONTRIBUTING.md) for packaging and checks. Licensed under [MIT](LICENSE). Independent project, not affiliated with Microsoft.
