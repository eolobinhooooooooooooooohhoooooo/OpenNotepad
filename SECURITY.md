# Security

Autosave is on by default. Unnamed notes and unsaved changes can be stored as plain-text recovery files under `%LOCALAPPDATA%\OpenNotepad\drafts`. These files are not encrypted. Each window locks its own draft, and an integrity checksum detects accidental damage; it is not authentication. Turn autosave off in Settings when local recovery storage is inappropriate. Turning it off does not erase existing drafts, and uninstalling preserves preferences and drafts.

Files changed by another program are not overwritten by autosave. A recovered note is detached if its original file changed or disappeared. Unreadable recovery files are retained for manual inspection. Explicitly saving or discarding the selected note removes its own draft, not other windows' drafts. Do not treat autosave as a backup system.

OpenNotepad reads and writes local plain-text files. It does not execute document contents, use a network service, or collect telemetry. Recent paths and reading preferences are stored under `%LOCALAPPDATA%\OpenNotepad`; clear the history from the File menu. Uninstalling retains those preferences by default.

Do not post sensitive documents, tokens, or personal paths in public issues. Use GitHub's private vulnerability reporting on this repository when available. If it is unavailable, open an issue asking for a private reporting channel without including exploit details or private data.

The latest release is the maintenance target. Older Windows compatibility does not imply continued Microsoft security support for that operating system. Download builds from this repository's Releases page and compare the published SHA-256 checksum. Releases are unsigned unless stated otherwise.
