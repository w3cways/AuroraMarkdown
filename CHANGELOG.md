# Changelog

[English overview](README.md) · [中文首页](README.zh-CN.md)

## 0.1.0 · Unreleased

### Native desktop app

- Share a C++17 editor core between AppKit on macOS and Win32 on Windows.
- Use native controls for the editor, sidebar, settings, and document menus.
- Create and rename workspace folders, drag documents between them, and delete a folder while keeping its contents.

### Documentation

- Added English and Simplified Chinese project pages and user guides with links to switch languages.
- Moved the rendering example to [docs/demo.md](docs/demo.md).
- Added the [MIT license](LICENSE), contribution guide, and a standalone source packaging script.

### Editor

- Edit paragraphs in place, compare source and preview side by side, or read with the formatting toolbar hidden.
- Render math, highlighted code, and Mermaid diagrams offline.
- Choose from 10 light and 10 dark themes. Set separate fonts for text, headings, and code.
- Follow the system language or choose English or Simplified Chinese manually.

### Files and conversion

- Open local folders, browse recent documents, and search across loaded text.
- Save local snapshots and JSON backups. Check for changes on disk before overwriting a document.
- Import and export common document formats. Save PDFs through the print dialog.
- Use on-device image text recognition and audio transcription on supported Macs.

### Validation

The macOS build passed the native tests on Apple Silicon and under Rosetta. On-device image text recognition passed on Apple Silicon. Hardware testing on Intel Macs and Windows PCs is still pending, along with speech authorization and transcription tests.
