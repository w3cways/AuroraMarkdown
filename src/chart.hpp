#pragma once
#include <string>
#include <vector>

namespace aurora {
using std::string;

struct Shape {
    // line/dash: (x,y) to (x+w,y+h). box/text: bounds, text centered.
    // slice: (x,y) center, w radius, h clockwise degrees from previous slice,
    // beginning at twelve o'clock. All coordinates use a top-left origin.
    string type;
    double x = 0, y = 0, w = 0, h = 0;
    int color = 0; // -1 foreground, -2 secondary, otherwise a palette index.
    string text;
};

struct Chart {
    double height = 0;
    std::vector<Shape> shapes;
};

// Sequence and pie charts. Empty result means fall back to the source.
Chart chart(const string &mermaid, double width);

} // namespace aurora
