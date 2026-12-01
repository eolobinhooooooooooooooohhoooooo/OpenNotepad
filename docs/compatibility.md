# Compatibility

## Windows

OpenNotepad uses C++17, Win32, and the Windows RichEdit control. The MSVC runtime is statically linked. The installer carries x86, x64, and ARM64 application builds and does not download dependencies.

| System | Intended architecture | Validation |
| --- | --- | --- |
| Windows 11, build 26300 | x64 | 101 file/history checks and 49 UI checks passed; install, reinstall, and uninstall tested |
| Windows 11, build 26300 | x86 under WOW64 | Build and the same 150 automated checks passed |
| Windows 10, build 10240 and later | x86 / x64 | API baseline targeted; OS runtime testing pending |
| Windows 10 / 11 on ARM | ARM64 | Native binary cross-built successfully; hardware runtime testing pending |

This initial release does not claim that every Windows build has been tested. Windows S mode, enterprise application policies, or Windows SmartScreen may restrict unsigned desktop executables. The installer itself may use Windows' x86 emulation on ARM, but installs the native ARM64 application.

The x64 executable's import table contains only Windows system libraries; it does not import a separate MSVC or .NET runtime. Local installer tests confirmed that the Start menu entry and Open with registration are added and removed, while preferences, the default `.txt` association, and the system Notepad remain unchanged. These are current-account checks, not a clean-machine or every-build certification. Manual Narrator, high-contrast, and multi-monitor/DPI coverage is still pending.

## Files

- Supported: plain text, including `.txt`, `.text`, `.md`, `.markdown`, `.log`, `.csv`, `.tsv`, `.ini`, `.cfg`, `.conf`, `.json`, `.xml`, `.yaml`, and `.yml`.
- CSV/TSV open as text, not a spreadsheet. Markdown is not rendered.
- Encodings: strict UTF-8 with or without BOM, UTF-16 LE/BE with BOM, and explicit Windows-1252 fallback.
- Likely binary files, UTF-32, invalid Unicode, and files over 64 MB are rejected. Control-character detection is a heuristic; some text logs containing terminal control sequences are intentionally rejected.
- Unchanged mixed-line-ending files round-trip byte-for-byte. Saving edited mixed-ending text asks before normalizing to the selected line ending.
- The file limit is a safety cap, not a guarantee of smooth editing near 64 MB. Large-file loading is synchronous in this first release; use a dedicated large-file viewer if responsiveness is important.
- One document per window. No autosave or crash recovery: save important work explicitly.
- Recent files and reading positions are local and clearable. Unsaved text is not stored between sessions.
- No PDF, DOCX, RTF, or EPUB support in this release.
