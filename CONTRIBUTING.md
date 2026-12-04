# Contributing

Keep changes focused on reading and everyday plain-text editing. Open an issue before proposing a substantial feature. Include reproduction steps and the Windows build for bug reports; never attach private documents or credentials.

## Development

Use Visual Studio 2022 Build Tools, the Windows SDK, and CMake 3.24 or newer. The C++ CMake tools component supplies CMake. ARM64 builds also need the ARM64 MSVC toolchain.

```powershell
cmake --preset x64
cmake --build --preset x64
ctest --preset x64
```

Use the `x86` and `arm64` presets for other architectures. ARM64 tests must run on ARM64 Windows, not an x64 machine. Runtime libraries are linked statically; do not add an end-user dependency without discussion.

Configure with `cmake --preset x64 -DOPENNOTEPAD_ANALYZE=ON` to run MSVC static analysis on application sources. x64 CI enables it, with warnings treated as errors. Use `-DOPENNOTEPAD_ANALYZE=OFF` to restore the normal local build. The test suites cover document formats, preferences, recovery, UI/dialogs, failure paths, default-app guidance, scrolling, and input edge cases.

For memory checks, use a separate build directory and the MSVC AddressSanitizer component. From a Visual Studio developer shell, configure with `cmake -S . -B build/asan-x64 -G "Visual Studio 17 2022" -A x64 "-DCMAKE_CXX_FLAGS=/fsanitize=address /Zi" "-DCMAKE_EXE_LINKER_FLAGS=/INCREMENTAL:NO /DEBUG"`, build Release, and run the tests with the matching MSVC AddressSanitizer runtime directory on PATH. `ASAN_OPTIONS=alloc_dealloc_mismatch=1:halt_on_error=1` enables strict mismatch checks. Never package this instrumented build as a normal release.

Before opening a pull request:

- Run the tests and keep `/W4 /WX` builds clean.
- Format C++ with the repository's `.clang-format`.
- Check opening, saving, undo, reading mode, and keyboard navigation.
- Keep recovery tests isolated with `OPENNOTEPAD_DATA_DIR`; never use personal drafts or preferences as fixtures.
- Test at different DPI settings if the layout changes.
- Keep comments for non-obvious decisions. Avoid unrelated refactors.

## Installer

Build all three release presets, then compile `packaging/installer.iss` with Inno Setup 6.7 or newer:

```powershell
ISCC.exe packaging\installer.iss
```

The offline setup is written to `dist/OpenNotepad-Setup.exe`. Run `powershell -File scripts/test-installer.ps1` only when no existing OpenNotepad installation is present. It refuses both working and incomplete installations, and checks the installed version, native architecture, SHA-256 against the build payload, startup, registration, reinstall, and uninstall. Its application data is isolated; it must never change default file associations or the system Notepad.

## Publishing

Only reviewed source, tests, packaging scripts, and public documentation belong in Git. Before staging, run `git status --short --ignored`. After staging, run `powershell -File scripts/audit-repository.ps1 -Staged` and `git diff --cached --check`.

The root `.gitignore` allows only known project paths. It also excludes credentials, private keys, local environment files, binaries, logs, and archives inside allowed folders. It is a guardrail, not a substitute for reviewing the complete staged file list and diff. Build outputs belong in GitHub Releases, never source commits.

`ci.yml` and `release.yml` call the same `build.yml` workflow, including installer validation for pull requests. `scripts/check-version.ps1` prevents metadata drift. Tagging `v*` publishes only validated package artifacts after checking the tag and SHA-256 manifest. Failed tags are not rewritten. Download and test the published installer before announcing completion. GitHub Actions remain SHA-pinned; Dependabot proposes updates. Builds are not code-signed.

`scripts/check-assets.ps1 -Directory dist` requires exactly the four named payloads and `SHA256SUMS.txt`, unique manifest entries, and matching hashes. The same check runs before artifact upload and publication; publication uses an explicit asset list. `scripts/test-assets.ps1` tests malformed/duplicate/missing entries, corrupted/missing payloads, unsafe paths, and unexpected files and is registered with CTest.
