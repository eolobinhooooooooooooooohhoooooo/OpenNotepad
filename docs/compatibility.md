# Compatibility

## Windows

OpenNotepad uses C++17, Win32, and the Windows RichEdit control. The MSVC runtime is statically linked. The installer carries x86, x64, and ARM64 application builds and does not download dependencies.

| System | Intended architecture | Validation |
| --- | --- | --- |
| Windows 11, build 26300 | x64 | 161 document/preferences/history, 459 recovery, 230 UI/dialog, and 79 failure-path checks passed |
| Windows 11, build 26300 | x86 under WOW64 | Build and the same 929 automated checks passed |
| Windows 10, build 10240 and later | x86 / x64 | API baseline targeted; OS runtime testing pending |
| Windows 10 / 11 on ARM | ARM64 | Earlier native binary cross-built successfully; current changes and hardware runtime testing pending |

This initial release does not claim that every Windows build has been tested. Windows S mode, enterprise application policies, or Windows SmartScreen may restrict unsigned desktop executables. The installer itself may use Windows' x86 emulation on ARM, but installs the native ARM64 application.

The x64 executable's import table contains only Windows system libraries; it does not import a separate MSVC or .NET runtime. Local installer tests confirmed that the Start menu entry and Open with registration are added and removed, while preferences, the default `.txt` association, and the system Notepad remain unchanged. These are current-account checks, not a clean-machine or every-build certification. Manual Narrator, high-contrast, and multi-monitor/DPI coverage is still pending.

The installer registers **OpenNotepad (Notepad)** in Start and registers supported text extensions with Windows Default Apps. Search availability depends on Windows indexing and policy; the application never replaces `notepad.exe`. First launch offers the official Default Apps page. Windows 11 versions with the supported URI open the OpenNotepad-specific page; older Windows versions may open the general Default Apps page. File associations change only after the user confirms them in Windows.

Preferences are written to a flushed temporary file and atomically replaced. A failed write preserves the previous settings and is reported in the app; closing after a preference failure requires confirmation. These preferences are separate from document and recovery data.

Windows merge preference changes under a shared write lock: an older window does not overwrite unrelated changes made in another window. Explicit changes to the same preference use the last successful save. Clearing recent history invalidates older windows' pending history and reading positions, so closing them does not restore the cleared list. A successful save refreshes that window's preferences and history baseline.

## Files

- Supported: plain text, including `.txt`, `.text`, `.md`, `.markdown`, `.log`, `.csv`, `.tsv`, `.ini`, `.cfg`, `.conf`, `.json`, `.xml`, `.yaml`, and `.yml`.
- CSV/TSV open as text, not a spreadsheet. Markdown is not rendered.
- Encodings: strict UTF-8 with or without BOM, UTF-16 LE/BE with BOM, and explicit Windows-1252 fallback.
- Likely binary files, UTF-32, invalid Unicode, and files over 64 MB are rejected. Control-character detection is a heuristic; some text logs containing terminal control sequences are intentionally rejected.
- Unchanged mixed-line-ending files round-trip byte-for-byte. Saving edited mixed-ending text asks before normalizing to the selected line ending.
- The file limit is a safety cap, not a guarantee of smooth editing near 64 MB. Large-file loading is synchronous in this first release; use a dedicated large-file viewer if responsiveness is important.
- One document per window. Separate windows keep independent recovery drafts.
- Recent files and reading positions are local and clearable.
- Autosave waits for a short typing pause and is on by default. It saves named files in place and keeps unsaved notes as local drafts.
- A file changed by another program is not overwritten automatically; the draft is retained. Choose Save and confirm, or Save as.
- A draft is recovered at the next launch without a file argument. Use File > Recover saved note for remaining drafts. Recovered text stays marked as unsaved. A recovered conflict is detached from the changed original.
- Mixed line endings are not normalized by autosave; the manual Save confirmation still applies.
- Turning autosave off keeps the normal close prompt.
- Recovery writes and named-file saves run synchronously after a typing pause. Keep explicit backups for important work; edits made since the last completed autosave can still be lost in a crash.
- Cancelled or failed file switches, unavailable or damaged recovery candidates, interrupted close confirmations, and cancelled Windows shutdowns preserve the current note's recovery draft. Explicitly discarded drafts are removed only when the replacement, close, or shutdown is committed.
- No PDF, DOCX, RTF, or EPUB support in this release.
