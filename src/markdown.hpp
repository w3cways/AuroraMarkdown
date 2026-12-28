#pragma once
#include "library.hpp"
#include <string_view>
#include <vector>

namespace aurora {
struct Run {
    string text;
    bool bold = false, italic = false, strike = false, code = false, math = false;
    string link, image;        // links include #anchor or [[Note]], image is local URL
    string token;              // syntax colour: keyword, string, number, comment
    int row = -1, column = -1; // in table cells only, zero based
};
struct Block {
    size_t start = 0, end = 0; // Half-open source UTF-8 byte offsets excluding final LF
    string type;               // heading, paragraph, list, quote, table, code, diagram, math, rule
    int level = 0, columns = 0;
    string language; // fenced code
    std::vector<Run> runs;
    string plain() const; // rendered text; tables separated by tabs and newlines
};
std::vector<Block> markdown(const string &source);
string decodeURL(std::string_view value);
string decodeEntity(std::string_view entity); // one complete &name; or &#number; reference
struct Diagram {
    std::vector<string> labels;
    std::vector<std::pair<int, int>> edges;
    bool vertical = false;
    std::vector<string> edgeLabels; // parallel to edges, empty string for unlabeled edges
};
Diagram flowchart(const string &mermaid); // empty if unsupported
string mathText(const string &latex);
} // namespace aurora
