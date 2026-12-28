#pragma once

#include <windows.h>

#include "icons.hpp"
#include "theme.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <d2d1.h>
#include <dwrite.h>
#include <map>
#include <memory>
#include <stdexcept>
#include <wincodec.h>
#include <wrl/client.h>

namespace native {
using Microsoft::WRL::ComPtr;
using std::string;
using std::vector;
using std::wstring;
using Color = unsigned;
using Point = D2D1_POINT_2F;
using Rect = D2D1_RECT_F;
inline Rect rect(float x, float y, float w, float h) { return {x, y, x + w, y + h}; }
inline bool has(Rect r, Point p) {
    return r.left <= p.x && p.x < r.right && r.top <= p.y && p.y < r.bottom;
}
inline Color rgb(const string &hex) {
    return hex.size() == 7 && hex.front() == '#'
               ? static_cast<Color>(strtoul(hex.c_str() + 1, nullptr, 16))
               : 0;
}
inline Color mix(Color a, Color b, float t) {
    Color c = 0;
    for (int shift : {0, 8, 16})
        c |= static_cast<Color>(((a >> shift) & 255) * (1 - t) + ((b >> shift) & 255) * t + .5f)
             << shift;
    return c;
}
inline COLORREF winColor(Color c) { return RGB(c >> 16, c >> 8, c); }
inline void require(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("graphics");
}
inline wstring wide(const string &s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    wstring result(n, L' ');
    if (n)
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), result.data(), n);
    return result;
}
inline string utf(const wstring &s) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()),
                                nullptr, 0, nullptr, nullptr);
    if (!n && !s.empty())
        throw std::runtime_error("encoding");
    string result(n, ' ');
    if (n)
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()),
                            result.data(), n, nullptr, nullptr);
    return result;
}
struct Palette {
    bool dark = false, aurora = false;
    Color bg, fg, accent, muted, soft, panel, tint, line, hover, purple, blue, on;
    void use(int i) {
        auto &t = aurora::themes[i];
        dark = i >= 10;
        aurora = i == 0 || i == 10;
        bg = rgb(t.bg);
        fg = rgb(t.fg);
        accent = rgb(t.accent);
        muted = aurora ? (dark ? 0xb0bfd6 : 0x52607a) : mix(bg, fg, .64f);
        soft = aurora ? (dark ? 0x131d30 : 0xf3f7fc) : mix(bg, fg, dark ? .05f : .035f);
        panel = aurora ? (dark ? 0x111c30 : 0xeff7ff) : mix(soft, accent, .02f);
        tint = aurora ? (dark ? 0x123d42 : 0xccf5ef) : mix(bg, accent, dark ? .18f : .13f);
        line = mix(bg, fg, .12f);
        hover = mix(bg, accent, dark ? .15f : .10f);
        purple = dark ? 0xd9a5ff : 0x8e4eac;
        blue = dark ? 0x61c8ff : 0x1c60ad;
        on = dark ? bg : aurora ? 0x082942 : 0xffffff;
    }
};

// All coordinates are device-independent pixels. A DC render target lets the
// same text layouts draw on screen and on the native printer's page bitmap.
class Canvas {
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1StrokeStyle> round;
    std::map<Color, ComPtr<ID2D1SolidColorBrush>> brushes;
    std::map<std::tuple<wstring, float, bool, bool>, ComPtr<IDWriteTextFormat>> fonts;

  public:
    ComPtr<IDWriteFactory> writer;
    std::map<wstring, ComPtr<IDWriteFontCollection>> custom;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<IWICImagingFactory> codec;
    void initialize() {
        require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()));
        require(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                    reinterpret_cast<IUnknown **>(writer.GetAddressOf())));
        require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&codec)));
        auto style = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                 D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        require(factory->CreateStrokeStyle(style, nullptr, 0, &round));
        createTarget();
    }
    void createTarget() {
        brushes.clear();
        target.Reset();
        auto props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        require(factory->CreateDCRenderTarget(&props, &target));
    }
    void begin(HDC dc, const RECT &bounds, float dpi) {
        require(target->BindDC(dc, &bounds));
        target->SetDpi(dpi, dpi);
        target->BeginDraw();
        target->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    ID2D1Brush *brush(Color c) {
        auto &b = brushes[c];
        if (!b)
            require(target->CreateSolidColorBrush(D2D1::ColorF(c), &b));
        return b.Get();
    }
    void fill(Rect r, Color c, float radius = 0) {
        if (radius)
            target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush(c));
        else
            target->FillRectangle(r, brush(c));
    }
    void border(Rect r, Color c, float radius = 6) {
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush(c), 1);
    }
    void line(Point a, Point b, Color c, float width = 1) {
        target->DrawLine(a, b, brush(c), width, round.Get());
    }
    void slice(Point center, float radius, float start, float degrees, Color color) {
        if (degrees <= 0 || radius <= 0)
            return;
        if (degrees >= 359.999f) {
            target->FillEllipse(D2D1::Ellipse(center, radius, radius), brush(color));
            return;
        }
        auto point = [&](float angle) {
            float radians = angle * .01745329252f;
            return Point{center.x + std::sin(radians) * radius, center.y - std::cos(radians) * radius};
        };
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        require(factory->CreatePathGeometry(&path));
        require(path->Open(&sink));
        sink->BeginFigure(center, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(point(start));
        sink->AddArc(D2D1::ArcSegment(point(start + degrees), D2D1::SizeF(radius, radius), 0,
                                      D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                      degrees > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        require(sink->Close());
        target->FillGeometry(path.Get(), brush(color));
    }
    void gradient(Rect r, Point from, Point to, const vector<Color> &colors, float radius = 0) {
        vector<D2D1_GRADIENT_STOP> stops;
        for (size_t i = 0; i < colors.size(); i++)
            stops.push_back({float(i) / (colors.size() - 1), D2D1::ColorF(colors[i])});
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1LinearGradientBrush> b;
        require(target->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()),
                                                     &collection));
        require(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to),
                                                  collection.Get(), &b));
        target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), b.Get());
    }
    void icon(const string &name, float cx, float cy, Color color, float size = 18) {
        float s = size / 24;
        for (const auto &path : aurora::iconPaths(name)) {
            Point last{};
            for (size_t i = 0; i < path.size(); ++i) {
                Point p{cx + (path[i].x - 12) * s, cy + (path[i].y - 12) * s};
                if (i)
                    line(last, p, color, 1.75f * s);
                last = p;
            }
        }
    }
    void moreButton(float x, float y, const Palette &p, bool hover, bool selected, float size = 16) {
        if (hover)
            fill(rect(x - 13, y - 13, 26, 26), selected ? mix(p.tint, p.accent, .18f) : p.tint, 6);
        icon("Ellipsis", x, y, hover ? p.accent : p.muted, size);
    }
    IDWriteTextFormat *font(const wstring &family, float size, bool bold, bool centered = false) {
        auto &f = fonts[{family, size, bold, centered}];
        if (!f) {
            require(writer->CreateTextFormat(
                family.c_str(), custom.count(family) ? custom.at(family).Get() : nullptr,
                bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f));
            f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (centered)
                f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        return f.Get();
    }
    void label(const wstring &s, Rect r, Color color, float size = 14, bool bold = false,
               bool centered = false, const wstring &family = L"Segoe UI") {
        if (s.empty() || r.right <= r.left || r.bottom <= r.top)
            return;
        target->DrawText(s.data(), static_cast<UINT32>(s.size()), font(family, size, bold, centered), r,
                         brush(color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void clip(Rect r) { target->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED); }
    void unclip() { target->PopAxisAlignedClip(); }
    ComPtr<ID2D1Bitmap> bitmap(const string &bytes) {
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> conversion;
        ComPtr<ID2D1Bitmap> bitmap;
        require(codec->CreateStream(&stream));
        require(stream->InitializeFromMemory(reinterpret_cast<BYTE *>(const_cast<char *>(bytes.data())),
                                             static_cast<DWORD>(bytes.size())));
        require(codec->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                               &decoder));
        require(decoder->GetFrame(0, &frame));
        UINT w = 0, h = 0;
        require(frame->GetSize(&w, &h));
        if (!w || !h || uint64_t(w) * h > 32000000)
            throw std::runtime_error("image");
        require(codec->CreateFormatConverter(&conversion));
        require(conversion->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
        require(target->CreateBitmapFromWicBitmap(conversion.Get(), nullptr, &bitmap));
        return bitmap;
    }
};
} // namespace native
