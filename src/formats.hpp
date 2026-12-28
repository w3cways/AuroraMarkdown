#pragma once

#include "library.hpp"

namespace aurora {

// Import a local file as UTF-8 Markdown. macOS also uses PDFKit and the system
// document reader for PDF, DOC and RTF. No network or archive extraction on disk.
string importDocument(const Path &path);

// Images are raw bytes indexed by the document-relative path. Only images
// explicitly referenced by the Markdown can be loaded through the file registry.
using Images = std::map<string, string>;
Images collectImages(Library &, const string &nativeId, const string &markdown);

// Return bytes for the native save dialog. PDF uses the platform print dialog.
string exportDocument(const string &format, const string &title, const string &markdown,
                      const Images &images = {}, const string &language = "");
string bundleDocument(const string &filename, const string &markdown, const Images &images);

} // namespace aurora
