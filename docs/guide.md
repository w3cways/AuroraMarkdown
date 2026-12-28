# AuroraMarkdown user guide

**English** · [简体中文](guide.zh-CN.md) · [Project home](../README.md)

This guide covers the unreleased native version of AuroraMarkdown 0.1.0. It shares the local workspace with earlier builds. Before switching builds, save your notes, export a backup, and close the other app.

## Open a folder or a single file

Click the folder icon beside **New** to scan a folder. The sidebar lists directories that contain supported documents. If another program adds, moves, or removes files, reopen the folder to scan it again.

Use the clock at the top of the sidebar to open recent documents and the magnifying glass to search their contents. The icons at the bottom of the sidebar open **Backup**, **Convert**, and **Settings**, from left to right. Hover over an icon to see its name and any keyboard shortcut. Click the workspace heading to collapse or expand the folder tree. The app remembers this choice between sessions.

Use **Open file** or **Open folder** to edit a file on disk. Dragging a document from Finder or File Explorer into the editor imports a copy. Use **Save as** when you want to keep the original.

The editor reads UTF-8 files ending in `.md`, `.markdown`, `.mdown`, `.mdx`, and `.txt`. It treats MDX as text. Each file can be up to 8 MiB. A folder scan reads up to 1,500 documents and 32 MiB in total. Hidden entries, symbolic links, and `node_modules` are skipped.

### Organize workspace folders

- Click the folder with a plus sign beside the workspace heading to create a folder. Empty folders are available when you create a note.
- Hover over a folder and click **…**, or right-click it, to create a subfolder. You can also rename and delete sample folders and folders you created in the app. Those two actions are unavailable for physical folders.
- Drag a document in the sidebar onto a folder or onto the workspace heading to return it to the root. Press Esc to cancel. This changes its location within the workspace and preserves its version history. Saving a linked file still writes to the original location on disk.
- When you confirm deletion of a folder, its documents and subfolders move up one level. A name conflict stops the operation so you can resolve it first.

### Remove a document or delete its source

Hover over a document in the sidebar and click **…**, or right-click the document. Press Esc to dismiss the menu. The **More** menu in the top bar acts on the current document.

- **Remove from workspace** clears the local copy, its recent entry and its version history. The file stays on disk. Open it or its folder again to load it.
- **Delete source file** is available for files opened directly or saved in the desktop app. Check the full path in the system prompt before moving the file to the macOS Trash or Windows Recycle Bin. The app also removes the local copy and its history. Linked images stay in place.

Both actions discard unsaved edits. Save or back up anything you want to keep first. The editor's Undo button cannot restore a removed document.

## Write and navigate

Click a paragraph in **Live** to edit it. Press `Esc` to return to the rendered paragraph. Choose **Split** for a resizable source pane and synchronized preview, or **Read** to hide the toolbar. The [demo](demo.md) includes a formula, a JavaScript example, and a Mermaid flowchart.

![AuroraMarkdown 0.1.0 in dark mode with Markdown source on the left and the rendered note on the right](../shots/split-en.png)

### Native preview

The editor renders headings, links, lists, tables, block quotes, and code locally. HTML tags appear as text. Use relative image paths such as `./images/photo.png` within the note’s folder. The preview skips remote images and paths that lead outside that folder.

- **Math** uses native text for common TeX commands, including Greek letters, fractions, square roots, and numeric superscripts. More complex formulas can show unconverted commands or different spacing.
- **Code** uses basic highlighting for keywords, strings, comments, and numbers. The app displays code without executing it.
- **Diagrams** support a subset of Mermaid. Put each statement on its own line in a fenced `mermaid` block.

| Diagram type | Native preview |
| --- | --- |
| `flowchart` or `graph` | Nodes, arrows, and branch labels. Node shapes share a rounded box style. |
| `sequenceDiagram` | Participants, actors, aliases, and messages such as `A->>B: Save` and `B-->>A: Done`. |
| `pie` | An optional title and quoted labels with nonnegative decimal values, such as `"Done" : 9`. Add `showData` after `pie` to include the values in the legend. |

The native renderer skips custom styles and configuration directives. Complex layouts, activation bars, loops, and unsupported diagram types can appear as plain source or lose details.

These limits affect the preview. Saving the Markdown keeps the source syntax.

### Find and edit notes

Open **Settings → General → Command palette** to turn on Focus mode, switch on typewriter scrolling, or open the outline. **Search** looks through titles and text in loaded documents. A link such as `[[Field notes]]` opens a loaded note with that title.

Each document has its own undo history shared by Live and Split. Use the toolbar to undo or redo even after closing a paragraph, changing modes or switching documents. Reloading from disk clears that document’s undo history. Quitting the app clears all undo histories. Use **Version history** for older snapshots.

### Keyboard shortcuts

| Action | macOS | Windows |
| --- | --- | --- |
| New / Open / Save | `⌘N` / `⌘O` / `⌘S` | `Ctrl+N` / `Ctrl+O` / `Ctrl+S` |
| Undo / Redo | `⌘Z` / `⇧⌘Z` | `Ctrl+Z` / `Ctrl+Y` or `Ctrl+Shift+Z` |
| Save as | `⇧⌘S` | `Ctrl+Shift+S` |
| Recent / Search | `⇧⌘O` / `⇧⌘F` | `Ctrl+Shift+O` / `Ctrl+Shift+F` |
| Command palette / Settings | `⌘K` / `⌘,` | `Ctrl+K` / `Ctrl+,` |
| Live / Split / Read | `⌘1` / `⌘2` / `⌘3` | `Ctrl+1` / `Ctrl+2` / `Ctrl+3` |

## Language and appearance

Choose **Settings → General → Language**, or click the language icon in the top bar. **System default** uses Simplified Chinese for Chinese system languages, including Traditional Chinese variants, and English for other languages. Manual choices persist across restarts. Switching the interface preserves your text, filenames, and folder names. System file dialogs follow the operating system.

In **Appearance**, pick a theme for each light and dark mode. In **Typography**, select the body, heading, and code fonts, then adjust size, line height, width, paragraph spacing, and indentation. Choose a local font family or import a font for this app. TTF and OTF are the safest choices across platforms. TTC, WOFF, and WOFF2 support depends on the system text engine. The four icons under **General** change the workspace symbol inside the app.

## Save, restore, and back up

AuroraMarkdown saves drafts in its local data folder. Use **Save** to write the document to its chosen location. If another program edits the file, save your draft to a new file or use **Reload from disk**. The editor takes a snapshot before reloading.

- **Version history** keeps up to 24 snapshots per document. Restore a snapshot, review it, then save when ready.
- **Backup** exports text, folders, and history to a local JSON file. Restoring creates copies. Keep images and fonts separately.
- **Pasted images** go into the `images` folder beside the saved note. The app inserts a relative path. If you move a note, take its images with it. **Download ZIP with images** packages the document and its loaded images.

### Where data lives

| Platform | Application data folder |
| --- | --- |
| macOS | `~/Library/Application Support/AuroraMarkdown/` |
| Windows | `%LOCALAPPDATA%\AuroraMarkdown\` |

`workspace.json` stores documents, drafts, history, and preferences in plain text. `files.json` stores paths to files you have opened. Clearing Recent only clears the list. Save your drafts and make a backup before deleting local app data.

## Convert documents

Choose **Convert** in the sidebar. Conversion focuses on text and headings. Office files can lose page layout, formulas, charts, and embedded objects. Keep the originals and review the result before sharing.

| Direction | Formats |
| --- | --- |
| Import to Markdown | DOCX, PPTX, XLSX, EPUB, text-based PDF, local HTML, ODT, ODS, ODP, CSV, TSV, JSON, XML |
| Additional macOS imports | DOC, RTF |
| Export | HTML, DOCX, EPUB, RTF, ODT, LaTeX, plain text, Markdown |
| Save as PDF | Select PDF and use the system print dialog |

PDF import reads an existing text layer. macOS uses PDFKit. Windows requires a PDF text filter (`IFilter`) registered on the machine. A scanned page or a PDF with restricted text extraction may return no text.

On macOS, **Image OCR** extracts text from images. **Transcription** works with local audio files and requires permission plus an installed speech model for the selected language. If on-device recognition is unavailable, the app reports it and keeps the audio on the device. Both recognition tools are currently unavailable on Windows.
