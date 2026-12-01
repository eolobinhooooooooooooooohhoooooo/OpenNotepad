# OpenNotepad

<img src="resources/app.png" alt="OpenNotepad icon" width="64">

A native Windows text reader and editor with a dark theme and a full-window text area.

![OpenNotepad in reading mode](docs/images/preview.png)

[Empty editor](docs/images/editor.png) · [Settings](docs/images/settings.png)

## Install

**[Download OpenNotepad for Windows](https://github.com/eolobinhooooooooooooooohhoooooo/OpenNotepad/releases/download/v0.1.3/OpenNotepad-Setup.exe)** · [All releases](https://github.com/eolobinhooooooooooooooohhoooooo/OpenNotepad/releases)

Open the installer, select Install, and launch from the Start menu. It picks the right build automatically. No .NET, extra runtime downloads, account, or administrator access required under normal Windows policies.

Targets Windows 10 and 11 on x86, x64, and ARM64 where applicable. See [tested compatibility and current limits](docs/compatibility.md). Unsigned releases may trigger Windows SmartScreen.

## Features

- Read-only reading mode, always-on-top, find/replace, and drag-and-drop.
- Autosave with local draft recovery after a crash, plus protection against external edits.
- Full-width text with adjustable font, text size, and line spacing.
- UTF-8, UTF-16, and Windows-1252 with encoding and line-ending controls.
- Local preferences, clearable recent files, and saved reading positions. No ads, telemetry, cloud, or AI.

Opens `.txt`, `.md`, `.log`, `.csv`, and other plain-text files. Markdown is shown as text; PDF, Word, and other binary document formats are not supported.

## Build

Install Visual Studio 2022 Build Tools with the C++ workload and CMake. From a shell with CMake on PATH:

```powershell
cmake --preset x64
cmake --build --preset x64
ctest --preset x64
.\build\x64\Release\OpenNotepad.exe
```

See [contributing](CONTRIBUTING.md) for packaging and checks. Licensed under [MIT](LICENSE). Independent project, not affiliated with Microsoft.
