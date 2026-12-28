#include "chart.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace aurora;
namespace {
void verify(bool ok, int line) {
    if (!ok)
        throw std::runtime_error("Chart check failed at line " + std::to_string(line));
}
#define check(condition) verify((condition), __LINE__)

bool label(const Chart &chart, const string &text) {
    return std::any_of(chart.shapes.begin(), chart.shapes.end(), [&](const Shape &s) {
        return s.type == "text" && s.text == text;
    });
}

int count(const Chart &chart, const string &type) {
    return int(std::count_if(chart.shapes.begin(), chart.shapes.end(), [&](const Shape &s) {
        return s.type == type;
    }));
}

void bounds(const Chart &chart, double width) {
    check(chart.height > 0 && !chart.shapes.empty());
    for (const auto &s : chart.shapes) {
        check(std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.w) && std::isfinite(s.h));
        check(s.x >= 0 && s.y >= 0 && s.x <= width && s.y <= chart.height);
        if (s.type == "slice") {
            check(s.w > 0 && s.h > 0 && s.h <= 360);
            check(s.x - s.w >= 0 && s.x + s.w <= width);
            check(s.y - s.w >= 0 && s.y + s.w <= chart.height);
        } else {
            check(s.type == "box" || s.type == "text" || s.type == "line" || s.type == "dash");
            check(s.x + s.w >= 0 && s.x + s.w <= width);
            check(s.y + s.h >= 0 && s.y + s.h <= chart.height);
        }
    }
}

void sequence() {
    auto source = R"(sequenceDiagram
    title 编辑与存储
    actor A as Writer
    participant B as 草稿
    autonumber
    A->>+B: Save
    B->>B: Validate
    B-->>-A: Response: OK
    )";
    auto c = chart(source, 560);
    bounds(c, 560);
    check(label(c, "编辑与存储") && label(c, "Writer") && label(c, "草稿"));
    check(label(c, "1. Save") && label(c, "2. Validate") && label(c, "3. Response: OK"));
    check(count(c, "dash") == 3);
    bool forward = false, backward = false;
    for (const auto &s : c.shapes) {
        if (s.type == "line" && s.w > 100 && s.h == 0)
            forward = true;
        if (s.type == "dash" && s.w < -100 && s.h == 0)
            backward = true;
    }
    check(forward && backward);
    auto implicit = chart("sequenceDiagram\r\n%% Local only\r\nAlice -> Bob: Ping\r\nBob--xAlice: Failed", 250);
    bounds(implicit, 250);
    check(label(implicit, "Alice") && label(implicit, "Bob") && label(implicit, "Failed"));
}

void pie() {
    auto source = "pie showData title Status\n  \"已完成\" : 7.5\n  \"Open\" : 2.5\n  \"Other\" : 0\n";
    for (int width : {128, 300, 409, 410, 700}) {
        auto c = chart(source, width);
        bounds(c, width);
        check(count(c, "slice") == 2 && label(c, "Status") && label(c, "Open (2.5)"));
        check(label(c, "75%") && label(c, "25%") && label(c, "0%"));
        double sweep = 0;
        for (auto &s : c.shapes)
            if (s.type == "slice") {
                check(std::abs(s.h - (s.color == 0 ? 270 : 90)) < 1e-10);
                sweep += s.h;
            }
        check(std::abs(sweep - 360) < 1e-10);
    }
    auto single = chart("pie\ntitle: A group\n\"Only\": 1", 320);
    check(label(single, "A group") && label(single, "Only") && label(single, "100%"));
}

void invalid() {
    for (string source : {"", "flowchart LR\nA --> B", "pie title No slices", "pie\nx: 1",
                          "pie\n\"x\": -4", "pie\n\"x\": 0", "pie\n\"x\": 12.3.4", "pie\n\"x\": NaN",
                          "pie\n\"x\": 1e99", "sequenceDiagram", "sequenceDiagram\nparticipant",
                          "sequenceDiagram\nA ->> : bad", "sequenceDiagram\nA ->> B",
                          "sequenceDiagram\nA ->> B: OK\nloop repeat",
                          "%%{init: {}}%%\npie\n\"x\": 1"})
        check(chart(source, 600).shapes.empty());
    auto ok = "pie\n\"x\": 1";
    for (double width : {0., -42., 1e9, std::numeric_limits<double>::quiet_NaN()})
        check(chart(ok, width).height == 0);
    check(chart(string(65537, 'x'), 500).shapes.empty());
    string many = "sequenceDiagram\n";
    for (int i = 0; i < 65; ++i)
        many += "A->>B: Message\n";
    check(chart(many, 500).shapes.empty());
}
} // namespace

int main() {
    sequence();
    pie();
    invalid();
    std::cout << "Native chart tests passed\n";
}
