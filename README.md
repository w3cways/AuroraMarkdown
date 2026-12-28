# AuroraMarkdown

**English** · [简体中文](README.zh-CN.md)

A lightweight Markdown editor for macOS and Windows. Open a folder, click a paragraph to edit it, and see the result as you type. Your notes stay in their original folders. Writing, search, and preview work offline without an account.

[User guide](docs/guide.md) · [Rendering demo](docs/demo.md) · [Contributing](CONTRIBUTING.md) · [Changelog](CHANGELOG.md) · [MIT license](LICENSE)

**Native version 0.1.0 is unreleased.** The editor uses a shared C++17 core with AppKit on macOS and Win32 on Windows. It runs without Qt or an embedded browser.

![AuroraMarkdown in Live mode with workspace folders on the left, a flowchart, formula and code in the editor, and the outline on the right](shots/native-en.png)

*AuroraMarkdown 0.1.0 running natively on macOS.*

## Write, check, and read

- **Live** lets you edit a paragraph in place. Press `Esc` to hide its Markdown source.
- **Split** puts the source and preview side by side. Drag the divider to give a wide table or diagram more room.
- **Read** hides the formatting toolbar so you can review the whole document.

Open the [sample project report](docs/demo.md) in Split mode to compare the source with the preview. Native rendering supports common TeX symbols, basic code highlighting, and simple Mermaid flowcharts, sequence diagrams, and pie charts. See the [guide](docs/guide.md) for syntax limits.

## Work with local files

- **Organize** notes by dragging them between workspace folders. Connect related notes with `[[Wiki links]]`. Jump to a heading with the outline or search the text of loaded documents.
- **Customize** the editor with 10 light and 10 dark themes. Choose separate fonts for body text, headings, and code. Imported fonts stay inside the app.
- **Recover** earlier edits from up to 24 local snapshots per document. If another app has changed the file, AuroraMarkdown warns you before saving over it.
- **Convert** Word, Excel, and text-based PDFs to Markdown. Export to HTML, DOCX, or EPUB, or save a PDF from the print dialog. See the [guide](docs/guide.md) for formats and limitations.

## Build from source

Run the command for your platform at the project root. The C and C++ dependencies are included in `third_party/`. Both scripts build the app, run tests, and write the resulting package to `dist/native/`.

| Platform | Tools | Command |
| --- | --- | --- |
| macOS | Xcode Command Line Tools and CMake 3.21+ | `sh tools/macos.sh` |
| Windows | Visual Studio 2022 with Desktop development with C++, Windows SDK, CMake 3.21+, and PowerShell | `.\tools\windows.ps1` |

See [Contributing](CONTRIBUTING.md) for isolated tests and the source layout.

## Run a local build

The native app shares its local workspace with earlier builds. If you use an earlier build, save your documents, export a backup, and close it before opening the new app.

| Platform | Package | How to run |
| --- | --- | --- |
| macOS 14+ · Apple Silicon and Intel | `AuroraMarkdown-macOS-universal.zip` | Unzip, then drag `AuroraMarkdown.app` to Applications. |
| Windows 10/11 · x64 | `AuroraMarkdown-Windows-x64.zip` | Extract the entire archive and run `AuroraMarkdown.exe`. |

The Mac build is ad hoc signed and has not been notarized. The Windows build is unsigned. The native app has been tested on Apple Silicon. Testing on Intel Macs and Windows is still pending.

## Get started

1. Click the folder icon beside **New** and choose a folder containing Markdown files.
2. Open a file or create a note. Press `⌘S` on Mac or `Ctrl+S` on Windows to write it to disk. The first save of a new note asks you to choose a location.
3. Use the language icon in the top bar to choose **System default**, **简体中文**, or **English**. A Chinese system language selects Simplified Chinese. All other languages default to English. The app remembers a manual choice.

## License

AuroraMarkdown uses the [MIT License](LICENSE). Bundled dependencies have their own [license notices](resources/NOTICES.txt).
