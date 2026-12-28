#pragma once

#include "chart.hpp"
#include "editor.hpp"
#include "formats.hpp"
#include "markdown.hpp"
#include "win_graphics.hpp"
#include <limits>

namespace native {
using aurora::Block;
using aurora::Editor;
using aurora::Run;
using aurora::Selection;

struct Typography {
    float size = 18, leading = 1.76f, width = 825, spacing = 14, indent = 0;
    wstring body, heading, code;
    void refresh(const aurora::Json &s) {
        size = std::clamp(s.value("size", 18.f), 13.f, 30.f) *
               std::clamp(s.value("zoom", 100), 60, 180) / 100;
        leading = std::clamp(s.value("leading", 1.76f), 1.2f, 2.4f);
        width = std::clamp(s.value("width", 825.f), 440.f, 1200.f);
        spacing = std::clamp(s.value("spacing", 14.f), 0.f, 42.f);
        indent = std::clamp(s.value("indent", 0.f), 0.f, 4.f);
        auto face = [&](const char *key, const wchar_t *fallback) {
            auto name = wide(s.value(key, ""));
            return name.empty() ? wstring(fallback) : name;
        };
        body = face("body", L"Segoe UI");
        heading = face("heading", L"Segoe UI");
        code = face("code", L"Consolas");
    }
};
constexpr size_t none = std::numeric_limits<size_t>::max();

struct LineBox {
    Rect bounds{};
    ComPtr<IDWriteTextLayout> text;
    struct Link {
        DWRITE_TEXT_RANGE range;
        string url;
    };
    vector<Link> links;
    size_t offset = 0, length = 0;
    bool cell = false, head = false;
};
struct Element {
    float y = 0, height = 0;
    vector<LineBox> boxes;
    ComPtr<ID2D1Bitmap> image;
    aurora::Diagram graph;
    aurora::Chart chart;
    vector<Rect> nodes;
    bool vertical = false;
};
struct DocHit {
    size_t block = none, character = none;
    string link;
    bool copy = false;
};
class Document {
    Canvas &canvas;
    Palette &palette;
    Typography &type;
    LineBox flow(const vector<Run> &runs, const Block &block, float x, float y, float w,
                 bool header = false) {
        bool heading = block.type == "heading", code = block.type == "code" || block.type == "diagram",
             math = block.type == "math";
        float size = type.size * (heading ? (block.level == 1   ? 2.1f
                                             : block.level == 2 ? 1.42f
                                                                : 1.18f)
                                  : code  ? .94f
                                  : math  ? 1.35f
                                          : 1.f);
        const auto &family = heading ? type.heading
                             : code  ? type.code
                             : math  ? wstring(L"Cambria Math")
                                     : type.body;
        auto font = canvas.font(family, size, heading || header);
        LineBox box;
        box.offset = plain.size();
        box.head = header;
        if (block.type == "paragraph" && type.indent > 0)
            plain.append(static_cast<size_t>(type.indent * 2), L'\x2002');
        vector<DWRITE_TEXT_RANGE> ranges;
        for (const auto &run : runs) {
            auto start = plain.size();
            plain += wide(run.text);
            ranges.push_back(
                {static_cast<UINT32>(start - box.offset), static_cast<UINT32>(plain.size() - start)});
        }
        w = std::max(1.f, w);
        box.length = plain.size() - box.offset;
        require(canvas.writer->CreateTextLayout(plain.data() + box.offset,
                                                static_cast<UINT32>(plain.size() - box.offset), font, w,
                                                10000000, &box.text));
        box.text->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        box.text->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        if (math)
            box.text->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        float leading = heading ? 1.35f : code ? 1.55f : type.leading;
        box.text->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, leading * size,
                                 (leading * .5f + .35f) * size);
        for (size_t i = 0; i < runs.size(); ++i) {
            auto &r = runs[i];
            auto range = ranges[i];
            if (!range.length)
                continue;
            if (r.bold)
                box.text->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range);
            if (r.italic || r.math)
                box.text->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, range);
            if (r.strike)
                box.text->SetStrikethrough(TRUE, range);
            if (r.code && !code)
                box.text->SetFontFamilyName(type.code.c_str(), range);
            if (r.math)
                box.text->SetFontFamilyName(L"Cambria Math", range);
            bool link = !r.link.empty();
            if (link) {
                box.text->SetUnderline(TRUE, range);
                box.links.push_back({range, r.link});
            }
            Color ink = link || (r.code && !code)                        ? palette.accent
                        : r.token == "keyword"                           ? palette.blue
                        : (r.token == "number" || r.token == "function") ? palette.purple
                        : r.token == "string" || r.token == "comment"    ? palette.accent
                                                                         : palette.fg;
            if (ink != palette.fg)
                box.text->SetDrawingEffect(canvas.brush(ink), range);
        }
        DWRITE_TEXT_METRICS metrics{};
        require(box.text->GetMetrics(&metrics));
        box.bounds = rect(x, y, w, metrics.height);
        plain += L'\n';
        return box;
    }
    void table(const Block &b, Element &item) {
        using Row = std::map<int, vector<Run>>;
        std::map<int, Row> cells;
        for (const auto &run : b.runs)
            if (run.row >= 0 && run.column >= 0)
                cells[run.row][run.column].push_back(run);
        int columns = std::clamp(b.columns, 1, 256);
        float cw = width / columns;
        if (cells.empty() || cells.size() * columns > 60000 || b.columns > columns) {
            Run value;
            value.text = b.plain();
            item.boxes.push_back(flow({value}, b, 0, 0, width));
            item.height = item.boxes.back().bounds.bottom;
            return;
        }
        for (auto &row : cells) {
            size_t start = item.boxes.size();
            float y = item.height;
            for (int c = 0; c < columns; c++) {
                auto box = flow(row.second[c], b, c * cw + 9, y + 5, cw - 18, row.first == 0);
                box.cell = true;
                item.height = std::max(item.height, box.bounds.bottom + 5);
                item.boxes.push_back(std::move(box));
                if (c != columns - 1)
                    plain.back() = L'\t';
            }
            for (size_t i = start; i < item.boxes.size(); ++i)
                item.boxes[i].bounds.bottom = item.height - 5;
        }
    }
    void placeGraph(Element &item) {
        const auto &g = item.graph;
        size_t n = g.labels.size();
        if (n == 0 || n > 64) {
            item.graph = {};
            return;
        }
        vector<int> depth(n);
        // Forward edges determine levels. Back edges will be drawn as links
        // without adding unbounded depth for a cycle.
        for (auto [a, b] : g.edges)
            if (a < b && a >= 0 && size_t(b) < n)
                depth[b] = std::max(depth[b], depth[a] + 1);
        int levels = 1 + *std::max_element(depth.begin(), depth.end());
        vector<int> count(levels), used(levels);
        for (int d : depth)
            ++count[d];
        int lanes = *std::max_element(count.begin(), count.end());
        item.vertical = g.vertical || width < levels * 90.f;
        int columns = item.vertical ? lanes : levels, rows = item.vertical ? levels : lanes;
        float total = std::min(width, columns * 218.f - 64);
        float gap = columns == 1 ? 0 : std::min(64.f, total * .32f / (columns - 1));
        float w = (total - gap * (columns - 1)) / columns;
        item.height = rows * 94.f - 24;
        for (int d : depth) {
            int i = used[d]++;
            float x = item.vertical ? (i + .5f) * total / count[d] : d * (w + gap) + w * .5f;
            float y = item.vertical ? d * 94 + 35 : (i + .5f) * item.height / count[d];
            item.nodes.push_back(rect((width - total) / 2 + x - w / 2, y - 27, w, 54));
        }
    }
    void diagram(const Element &item) const {
        auto &g = item.graph;
        bool vertical = item.vertical;
        for (size_t i = 0; i < g.edges.size(); ++i) {
            auto [a, b] = g.edges[i];
            if (size_t(a) >= item.nodes.size() || size_t(b) >= item.nodes.size())
                continue;
            auto u = item.nodes[a], v = item.nodes[b];
            Point p{(u.left + u.right) * .5f, (u.top + u.bottom) * .5f},
                q{(v.left + v.right) * .5f, (v.top + v.bottom) * .5f};
            float k = (vertical ? q.y > p.y : q.x > p.x) ? 1.f : -1.f;
            if (vertical) {
                p.y = k > 0 ? u.bottom : u.top;
                q.y = k > 0 ? v.top : v.bottom;
            } else {
                p.x = k > 0 ? u.right : u.left;
                q.x = k > 0 ? v.left : v.right;
            }
            float mx = (p.x + q.x) * .5f, my = (p.y + q.y) * .5f;
            Point c = vertical ? Point{p.x, my} : Point{mx, p.y};
            Point d = vertical ? Point{q.x, my} : Point{mx, q.y};
            canvas.line(p, c, palette.accent);
            canvas.line(c, d, palette.accent);
            canvas.line(d, q, palette.accent);
            for (float f : {-3.f, 3.f})
                canvas.line(q, {q.x + (vertical ? f : -k * 6), q.y + (vertical ? -k * 6 : f)},
                            palette.accent, 1.5f);
            if (i < g.edgeLabels.size() && !g.edgeLabels[i].empty()) {
                auto label = wide(g.edgeLabels[i]);
                float w = std::min(vertical ? 148.f : 60.f, 13.f * label.size() + 6);
                auto r = rect(mx - w / 2, my - 12, w, 24);
                canvas.fill(r, palette.bg, 4);
                canvas.label(label, r, palette.accent, 12, false, true);
            }
        }
        for (size_t i = 0; i < item.nodes.size(); ++i) {
            auto r = item.nodes[i];
            auto c = i % 3 == 1 ? 0x349cfe : i % 3 == 2 ? 0xa779ff : palette.accent;
            canvas.fill(r, mix(palette.bg, c, .13f), 5);
            canvas.border(r, mix(palette.bg, c, .75f), 5);
            canvas.label(wide(g.labels[i]), r, palette.fg, std::min(type.size, 17.f), false, true,
                         type.body);
        }
    }
    void drawChart(const aurora::Chart &chart) const {
        const Color colors[] = {palette.accent, 0x259ff7, 0x8d64dc, 0xee9f35, 0xd45886, 0x54b468};
        float start = 0;
        for (auto &shape : chart.shapes) {
            float x = static_cast<float>(shape.x), y = static_cast<float>(shape.y);
            float w = static_cast<float>(shape.w), h = static_cast<float>(shape.h);
            Color color = shape.color == -1 ? palette.fg
                          : shape.color < 0 ? palette.muted
                                            : colors[shape.color % 6];
            if (shape.type == "line")
                canvas.line({x, y}, {x + w, y + h}, color, 1.2f);
            else if (shape.type == "dash") {
                float len = std::hypot(w, h);
                for (float i = 0; i < len; i += 8) {
                    float a = i / len, b = std::min(1.f, (i + 4) / len);
                    canvas.line({x + a * w, y + a * h}, {x + b * w, y + b * h}, color, 1.2f);
                }
            } else if (shape.type == "box") {
                float radius = std::min({5.f, w / 2, h / 2});
                canvas.fill(rect(x, y, w, h), mix(palette.bg, color, .17f), radius);
                canvas.border(rect(x, y, w, h), color, radius);
            } else if (shape.type == "text") {
                canvas.label(wide(shape.text), rect(x, y, w, h), color, 14, false, true, type.body);
            } else if (shape.type == "slice") {
                canvas.slice({x, y}, w, start, h, color);
                start += h;
            }
        }
    }
    void paintBox(const LineBox &box) const {
        auto r = box.bounds;
        if (box.cell) {
            Rect cell{r.left - 9, r.top - 5, r.right + 9, r.bottom + 5};
            if (box.head)
                canvas.fill(cell, palette.soft);
            canvas.border(cell, palette.line, 0);
        }
        size_t a = std::max(std::min(anchor, caret), box.offset);
        size_t b = std::min(std::max(anchor, caret), box.offset + box.length);
        if (a < b) {
            UINT32 count = 0;
            box.text->HitTestTextRange(static_cast<UINT32>(a - box.offset), static_cast<UINT32>(b - a),
                                       r.left, r.top, nullptr, 0, &count);
            vector<DWRITE_HIT_TEST_METRICS> pieces(count);
            if (count && SUCCEEDED(box.text->HitTestTextRange(static_cast<UINT32>(a - box.offset),
                                                              static_cast<UINT32>(b - a), r.left, r.top,
                                                              pieces.data(), count, &count)))
                for (auto &p : pieces)
                    canvas.fill(rect(p.left, p.top, p.width, p.height), mix(palette.bg, 0x3999ff, .3f));
        }
        canvas.target->DrawTextLayout({r.left, r.top}, box.text.Get(), canvas.brush(palette.fg));
    }

  public:
    vector<Block> blocks;
    vector<Element> items;
    wstring plain;
    float width = 0, height = 0;
    size_t anchor = 0, caret = 0;
    Document(Canvas &c, Palette &p, Typography &t) : canvas(c), palette(p), type(t) {}
    void layout(const string &source, const aurora::Images &images, float w) {
        width = std::max(25.f, w);
        height = 0;
        anchor = caret = 0;
        plain.clear();
        blocks = aurora::markdown(source);
        items.clear();
        if (blocks.empty())
            blocks.emplace_back();
        for (auto &b : blocks) {
            Element item;
            if (height)
                height += b.type == "heading" ? type.size * 1.2f : type.spacing;
            item.y = height;
            if (b.type == "diagram") {
                item.graph = aurora::flowchart(b.plain());
                placeGraph(item);
                if (item.nodes.empty()) {
                    item.chart = aurora::chart(b.plain(), width);
                    item.height = static_cast<float>(item.chart.height);
                }
                if (!item.nodes.empty() || !item.chart.shapes.empty()) {
                    plain += wide(b.plain()) + L'\n';
                }
            }
            if (b.type == "table")
                table(b, item);
            else if (b.type == "rule")
                item.height = 12;
            else if (item.graph.labels.empty() && item.chart.shapes.empty()) {
                float pad = b.type == "code" || b.type == "quote" ? 18 : 0;
                float y = b.type == "code" ? 34 : b.type == "quote" ? 8 : 0;
                vector<Run> text;
                for (auto &run : b.runs) {
                    auto it = images.find(run.image);
                    if (!run.image.empty() && it != images.end() && !item.image) {
                        try {
                            item.image = canvas.bitmap(it->second);
                            auto size = item.image->GetPixelSize();
                            y += std::min(width, static_cast<float>(size.width)) * size.height /
                                     size.width +
                                 5;
                            continue;
                        } catch (...) {
                        }
                    }
                    text.push_back(run);
                }
                if (!text.empty() || !item.image) {
                    item.boxes.push_back(flow(text, b, pad, y, width - 2 * pad));
                    item.height = item.boxes.back().bounds.bottom + (pad ? 12 : 0);
                } else
                    item.height = y;
            }
            height += item.height;
            items.push_back(std::move(item));
        }
    }
    float top(size_t i, size_t active, float editHeight) const {
        if (i >= items.size())
            return height;
        return items[i].y +
               (i > active && active < items.size() ? editHeight - items[active].height : 0);
    }
    void draw(Rect area, float scroll, size_t active = none, float editHeight = 0) const {
        canvas.clip(area);
        for (size_t i = 0; i < items.size(); ++i) {
            if (i == active)
                continue;
            auto &item = items[i];
            auto &b = blocks[i];
            float y = area.top + top(i, active, editHeight) - scroll;
            if (y + item.height < area.top)
                continue;
            if (y > area.bottom)
                break;
            canvas.target->SetTransform(D2D1::Matrix3x2F::Translation(area.left, y));
            if (b.type == "code") {
                auto bounds = rect(0, 0, width, item.height);
                canvas.fill(bounds, palette.soft, 9);
                canvas.border(bounds, palette.line, 9);
                canvas.label(wide(b.language), rect(15, 0, width - 54, 34), palette.muted, 12);
                canvas.icon("Copy", width - 20, 18, palette.muted);
            }
            if (b.type == "quote") {
                canvas.fill(rect(0, 0, width, item.height), palette.soft, 4);
                canvas.fill(rect(0, 0, 4, item.height), palette.accent, 2);
            }
            if (b.type == "rule")
                canvas.line({0, 6}, {width, 6}, palette.line);
            if (!item.graph.labels.empty())
                diagram(item);
            if (!item.chart.shapes.empty())
                drawChart(item.chart);
            if (item.image) {
                auto size = item.image->GetPixelSize();
                float w = std::min(width, static_cast<float>(size.width));
                canvas.target->DrawBitmap(item.image.Get(), rect(0, 0, w, w * size.height / size.width));
            }
            for (auto &box : item.boxes)
                paintBox(box);
            canvas.target->SetTransform(D2D1::Matrix3x2F::Identity());
        }
        canvas.unclip();
    }
    DocHit hit(Point p, size_t active, float editHeight) const {
        DocHit result;
        for (size_t i = 0; i < items.size(); ++i) {
            float y = top(i, active, editHeight);
            auto &item = items[i];
            if (i == active || p.y > y + item.height + type.spacing / 2)
                continue;
            result.block = i;
            p.y -= y;
            result.copy = blocks[i].type == "code" && p.x > width - 40 && p.y < 36;
            for (auto &box : item.boxes) {
                auto r = box.bounds;
                if (box.cell && !has({r.left - 9, r.top - 5, r.right + 9, r.bottom + 5}, p))
                    continue;
                BOOL trailing = FALSE, inside = FALSE;
                DWRITE_HIT_TEST_METRICS m{};
                box.text->HitTestPoint(p.x - r.left, p.y - r.top, &trailing, &inside, &m);
                result.character = box.offset + m.textPosition + (trailing ? m.length : 0);
                for (auto &link : box.links)
                    if (inside && m.textPosition >= link.range.startPosition &&
                        m.textPosition < link.range.startPosition + link.range.length)
                        result.link = link.url;
                break;
            }
            return result;
        }
        result.character = plain.size();
        return result;
    }
};
} // namespace native
