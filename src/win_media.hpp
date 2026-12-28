#pragma once

#include "win_document.hpp"
#include <commdlg.h>
#include <dwrite_3.h>

namespace native {

class Clipboard {
    bool opened;

  public:
    Clipboard(HWND owner) : opened(OpenClipboard(owner) != FALSE) {}
    ~Clipboard() {
        if (opened)
            CloseClipboard();
    }
    void write(const wstring &s) {
        if (!opened || s.empty())
            return;
        size_t length = (s.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, length);
        auto p = GlobalLock(memory);
        if (!p) {
            GlobalFree(memory);
            return;
        }
        memcpy(p, s.c_str(), length);
        GlobalUnlock(memory);
        if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory))
            GlobalFree(memory);
    }
    wstring text() {
        if (!opened)
            return {};
        auto mem = GetClipboardData(CF_UNICODETEXT);
        if (!mem)
            return {};
        size_t size = GlobalSize(mem);
        if (size > (64u << 20))
            throw std::runtime_error("too-large");
        auto data = static_cast<const wchar_t *>(GlobalLock(mem));
        if (!data)
            return {};
        wstring text(data, std::find(data, data + size / sizeof(wchar_t), L'\0'));
        GlobalUnlock(mem);
        return text;
    }
    string image(Canvas &canvas) {
        if (!opened)
            return {};
        if (auto mem = GetClipboardData(RegisterClipboardFormatW(L"PNG"))) {
            auto size = GlobalSize(mem);
            if (size && (size <= 16u << 20)) {
                auto p = static_cast<const char *>(GlobalLock(mem));
                if (p) {
                    string png(p, size);
                    GlobalUnlock(mem);
                    if (png.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0)
                        return png;
                }
            }
        }
        auto bitmap = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
        if (!bitmap)
            return {};
        ComPtr<IWICBitmap> source;
        ComPtr<IStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        require(canvas.codec->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapIgnoreAlpha, &source));
        UINT w = 0, h = 0;
        require(source->GetSize(&w, &h));
        if (uint64_t(w) * h > 32000000)
            throw std::runtime_error("too-large");
        require(CreateStreamOnHGlobal(nullptr, TRUE, &stream));
        require(canvas.codec->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
        require(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
        require(encoder->CreateNewFrame(&frame, nullptr));
        require(frame->Initialize(nullptr));
        require(frame->WriteSource(source.Get(), nullptr));
        require(frame->Commit());
        require(encoder->Commit());
        STATSTG stat{};
        require(stream->Stat(&stat, STATFLAG_NONAME));
        if (stat.cbSize.QuadPart > 16u << 20)
            throw std::runtime_error("too-large");
        string png(static_cast<size_t>(stat.cbSize.QuadPart), '\0');
        require(stream->Seek({}, STREAM_SEEK_SET, nullptr));
        ULONG read = 0;
        require(stream->Read(png.data(), static_cast<ULONG>(png.size()), &read));
        if (read != png.size())
            return {};
        return png;
    }
};

// Load fonts privately into DirectWrite and RichEdit. No font is installed in
// the user's operating system, and all handles are released at shutdown.
class Fonts {
    ComPtr<IDWriteFactory5> factory;
    ComPtr<IDWriteInMemoryFontFileLoader> loader;
    vector<HANDLE> resources;

  public:
    string add(Canvas &canvas, string data) {
        if (!loader) {
            require(canvas.writer.As(&factory));
            require(factory->CreateInMemoryFontFileLoader(&loader));
            require(factory->RegisterFontFileLoader(loader.Get()));
        }
        auto kind = factory->AnalyzeContainerType(data.data(), static_cast<UINT32>(data.size()));
        if (kind != DWRITE_CONTAINER_TYPE_UNKNOWN) {
            ComPtr<IDWriteFontFileStream> stream;
            require(
                factory->UnpackFontFile(kind, data.data(), static_cast<UINT32>(data.size()), &stream));
            UINT64 n = 0;
            require(stream->GetFileSize(&n));
            if (n > 64u << 20)
                throw std::runtime_error("too-large");
            const void *p = nullptr;
            void *context = nullptr;
            require(stream->ReadFileFragment(&p, 0, n, &context));
            data.assign(static_cast<const char *>(p), static_cast<size_t>(n));
            stream->ReleaseFileFragment(context);
        }
        ComPtr<IDWriteFontFile> file;
        ComPtr<IDWriteFontSetBuilder1> builder;
        ComPtr<IDWriteFontSet> set;
        ComPtr<IDWriteFontCollection1> collection;
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteLocalizedStrings> names;
        require(loader->CreateInMemoryFontFileReference(
            factory.Get(), data.data(), static_cast<UINT32>(data.size()), nullptr, &file));
        require(factory->CreateFontSetBuilder(&builder));
        require(builder->AddFontFile(file.Get()));
        require(builder->CreateFontSet(&set));
        require(factory->CreateFontCollectionFromFontSet(set.Get(), &collection));
        require(static_cast<IDWriteFontCollection *>(collection.Get())->GetFontFamily(0, &family));
        require(family->GetFamilyNames(&names));
        UINT32 n = 0;
        require(names->GetStringLength(0, &n));
        wstring name(n + 1, L' ');
        require(names->GetString(0, name.data(), n + 1));
        name.resize(n);
        canvas.custom[name] = collection;
        DWORD count = 0;
        if (auto handle =
                AddFontMemResourceEx(data.data(), static_cast<DWORD>(data.size()), nullptr, &count))
            resources.push_back(handle);
        return utf(name);
    }
    ~Fonts() {
        for (auto handle : resources)
            RemoveFontMemResourceEx(handle);
        if (factory && loader)
            factory->UnregisterFontFileLoader(loader.Get());
    }
};

inline void printDocument(HWND owner, const wstring &name, const string &markdown,
                          const aurora::Images &images, Typography type, Canvas &canvas) {
    struct Job {
        PRINTDLGW dlg{};
        HDC buffer = nullptr;
        HBITMAP dib = nullptr;
        HGDIOBJ old = nullptr;
        bool printing = false;
        ~Job() {
            if (printing)
                AbortDoc(dlg.hDC);
            if (buffer) {
                SelectObject(buffer, old);
                DeleteDC(buffer);
            }
            if (dib)
                DeleteObject(dib);
            if (dlg.hDC)
                DeleteDC(dlg.hDC);
            if (dlg.hDevMode)
                GlobalFree(dlg.hDevMode);
            if (dlg.hDevNames)
                GlobalFree(dlg.hDevNames);
        }
    } job;
    auto &dlg = job.dlg;
    dlg.lStructSize = sizeof(dlg);
    dlg.hwndOwner = owner;
    dlg.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
    if (!PrintDlgW(&dlg))
        return;
    auto dc = dlg.hDC;
    int pw = GetDeviceCaps(dc, HORZRES), ph = GetDeviceCaps(dc, VERTRES);
    if (pw <= 0 || ph <= 0)
        throw std::runtime_error("print");
    constexpr int w = 1800;
    int h = std::clamp(MulDiv(w, ph, pw), 450, 7200);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *pixels = nullptr;
    job.buffer = CreateCompatibleDC(nullptr);
    job.dib = CreateDIBSection(job.buffer, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!job.buffer || !job.dib)
        throw std::runtime_error("print");
    job.old = SelectObject(job.buffer, job.dib);
    Palette white;
    white.use(0);
    Document page(canvas, white, type);
    page.layout(markdown, images, 788);
    DOCINFOW meta{};
    meta.cbSize = sizeof(meta);
    meta.lpszDocName = name.c_str();
    if (StartDocW(dc, &meta) <= 0)
        return;
    job.printing = true;
    const float pageHeight = h / 2.f - 112;
    for (float y = 0; y < page.height;) {
        float bottom = y + pageHeight;
        for (auto &i : page.items)
            if (i.y > y && i.y < bottom && i.y + i.height > bottom && i.height < pageHeight) {
                bottom = i.y;
                break;
            }
        if (StartPage(dc) <= 0)
            throw std::runtime_error("print");
        canvas.begin(job.buffer, {0, 0, w, h}, 192);
        canvas.target->Clear(D2D1::ColorF(0xffffff));
        page.draw(rect(56, 56, 788, bottom - y), y);
        require(canvas.target->EndDraw());
        GdiFlush();
        if (StretchDIBits(dc, 0, 0, pw, ph, 0, 0, w, h, pixels, &info, DIB_RGB_COLORS, SRCCOPY) ==
                static_cast<int>(GDI_ERROR) ||
            EndPage(dc) <= 0)
            throw std::runtime_error("print");
        y = bottom;
    }
    EndDoc(dc);
    job.printing = false;
}
} // namespace native
