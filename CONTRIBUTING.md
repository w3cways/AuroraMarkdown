# Contributing to AuroraMarkdown

[English overview](README.md) · [中文首页](README.zh-CN.md) · [Changelog](CHANGELOG.md)

The native version of AuroraMarkdown 0.1.0 is under development and has not been released. Keep editing, search, and rendering available offline. When reporting a bug, use a short sample and remove private notes, paths, and recordings.

## Find the relevant code

| Path | Responsibility |
| --- | --- |
| [src/library.cpp](src/library.cpp) | File access, local storage, save conflicts, and moving a source file to the system trash |
| [src/editor.cpp](src/editor.cpp) | Shared C++17 workspace, editing, undo and redo, folders, search, and backups |
| [src/markdown.cpp](src/markdown.cpp) | Source ranges, formatted text, basic highlighting, math symbols, and flowcharts |
| [src/chart.cpp](src/chart.cpp) | Platform-independent shapes for sequence diagrams and pie charts |
| [src/formats.cpp](src/formats.cpp) | Local document import, export, and packaging notes with their images |
| [src/theme.hpp](src/theme.hpp) and [src/icons.hpp](src/icons.hpp) | Shared color palettes and icon geometry |
| [src/mac.mm](src/mac.mm) and [src/mac/](src/mac/) | Objective-C++ interface, AppKit text views, file dialogs, PDFKit, and on-device recognition |
| [src/windows.cpp](src/windows.cpp) and `src/win_*.hpp` | Win32 interface, Rich Edit, DirectWrite, Direct2D, and system file dialogs |
| [third_party/](third_party/) | Bundled C and C++ dependencies with their licenses |
| [tests/](tests/) | C++ regression tests |
| [tools/](tools/) | Desktop builds, icons, and packaging |
| [docs/](docs/) | User guides and the rendering example |

The [screenshots](shots/) in the READMEs and user guides show the native macOS app in English and Simplified Chinese.

## Build a desktop app

Run commands from the project root. The repository includes the parser, archive, XML, and JSON libraries. Building the native interface requires no JavaScript toolchain, Qt installation, or browser SDK. Keep [license notices](resources/NOTICES.txt) current when changing dependencies.

Both macOS and Windows builds take the app version from the `VERSION` argument of `project()` in [CMakeLists.txt](CMakeLists.txt). When changing it, update both READMEs, the user guides, and the changelog.

### macOS

Use the Xcode Command Line Tools and CMake 3.21 or later.

```sh
sh tools/macos.sh
```

This builds a universal arm64 and x86_64 target for macOS 14 or later in `build/native-mac/`. The script runs CTest, verifies both architectures, signs the app ad hoc, and places `AuroraMarkdown.app` and `AuroraMarkdown-macOS-universal.zip` in `dist/native/`.

### Windows

Use Visual Studio 2022 with the Desktop development with C++ workload, Windows SDK, CMake 3.21 or later, and PowerShell.

```powershell
.\tools\windows.ps1
```

The script builds an x64 Release target in `build/native-win/`, runs CTest, and writes `dist/native/AuroraMarkdown-Windows-x64.zip`. For PDF import tests, the host needs a registered PDF text filter.

## Test a change

The core tests cover file access and recycling, old workspaces, conflicts, undo and redo, UTF-8 edit ranges, rendering, and conversions. After a build, rerun CTest on the target platform.

```sh
ctest --test-dir build/native-mac --output-on-failure
```

```powershell
ctest --test-dir build/native-win -C Release --output-on-failure
```

Run the app’s native test directly to use a temporary workspace. On macOS, run it inside the build folder to keep the generated screenshots there. Add `--aurora-ocr-test` to exercise on-device image recognition as well.

```sh
(cd build/native-mac && ./AuroraMarkdown.app/Contents/MacOS/AuroraMarkdown --aurora-self-test)
```

The macOS test captures the built-in examples with a temporary workspace. To refresh the English and Chinese documentation, review `native-en.png`, `native-zh.png`, `split-en.png`, and `split-zh.png` in `build/native-mac/`, then copy those four images into `shots/`.

```powershell
.\build\native-win\Release\AuroraMarkdown.exe --aurora-self-test
```

For a focused manual check, use a disposable copy of [the demo](docs/demo.md). Normal launches share the local workspace with earlier builds. Save your documents, export a backup, and close any earlier build before launching the new one.

1. Open the demo in Live, edit the heading, press Escape, and try Undo and Redo. Switch to Split and verify the same text and history.
2. Check the formula, code, and flowchart in Split and Read. Try a sequence diagram and a pie chart from [the chart tests](tests/chart.cpp) at narrow and wide pane sizes. Check a Chinese input method, an emoji selection, and a relative image path.
3. Save a copy, edit it from another program, and confirm that AuroraMarkdown warns before overwriting it.
4. For interface changes, test English and Simplified Chinese in light and dark modes. For documentation changes, follow the language links in both directions.

## Package a source snapshot

Run `sh tools/source.sh` with the `zip` utility installed. It creates `dist/native/AuroraMarkdown-source.zip` even without a Git checkout. The script selects source files and licenses under `src/`, `tests/`, and `third_party/` by filename. It lists the public documentation, screenshots, assets, and build scripts individually. Update [tools/source.sh](tools/source.sh) when adding files for distribution.

Keep credentials and signing keys outside the project. Only use placeholders in `.env.example`. The source package has its own file selection rules, independent of `.gitignore`.

For a combined macOS and Windows build on a Mac, install the macOS llvm-mingw toolchain in `~/.local/opt/llvm-mingw/` and run `sh tools/bundle.sh`. To use a different installation, set `LLVM_MINGW` to the directory containing `bin/`, for example `LLVM_MINGW="/path/to/llvm-mingw" sh tools/bundle.sh`. The toolchain stays outside the project when you clean `build/`.

The script writes both desktop packages, a source archive, and `SHA256SUMS.txt` to `dist/native/`. The cross-build disables Windows tests. Run the Windows build and verify the app on a Windows machine before publishing.

## Describe your change

Explain the user-visible behavior, how to reproduce it, and what you tested. Mention the platform and any checks you could not run. Include before-and-after screenshots for visual changes. Keep [README.md](README.md) and [README.zh-CN.md](README.zh-CN.md) aligned when changing the public feature list.
