#include "markdown.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace aurora;

namespace {
void verify(bool ok, int line) {
    if (!ok)
        throw std::runtime_error("Markdown check failed at line " + std::to_string(line));
}
#define check(condition) verify((condition), __LINE__)

const Run &run(const Block &block, const string &label) {
    auto it = std::find_if(block.runs.begin(), block.runs.end(), [&](auto &r) { return r.text == label; });
    if (it == block.runs.end())
        throw std::runtime_error("Missing run: " + label + " in " + block.plain());
    return *it;
}

void offsets() {
    const string title = "# 你好🙂", paragraph = "段落 **加粗**\n第二行";
    const string code = "~~~~cpp\nint n = 1;\n\n~~~\n# still code\n~~~~";
    const string source = "\n" + title + "\n\n" + paragraph + "\n" + code + "\n\n## Next\n";
    auto blocks = markdown(source);
    check(blocks.size() == 4);
    size_t last = 0;
    for (auto &b : blocks) {
        check(b.start >= last && b.start <= b.end && b.end <= source.size());
        check(source.substr(last, b.start - last).find_first_not_of('\n') == string::npos);
        check(b.end == source.size() || source[b.end] == '\n');
        last = b.end;
    }
    check(blocks[0].type == "heading" && blocks[0].level == 1 && blocks[0].plain() == "你好🙂");
    check(blocks[1].type == "paragraph" && blocks[1].plain() == "段落 加粗\n第二行");
    check(blocks[2].type == "code" && blocks[2].language == "cpp");
    check(blocks[2].plain() == "int n = 1;\n\n~~~\n# still code");
    check(blocks[3].level == 2 && blocks[3].plain() == "Next");
    // Replacing a live block must preserve both surrounding blank lines.
    string copy = source;
    copy.replace(blocks[1].start, blocks[1].end - blocks[1].start, "Edited");
    check(copy == "\n" + title + "\n\nEdited\n" + code + "\n\n## Next\n");
    check(markdown("").front().start == 0 && markdown("").front().end == 0);
    check(markdown(" \n\n").size() == 1);
    auto partial = markdown("~~~text\n# heading\n\nmore");
    check(partial.size() == 1 && partial[0].plain() == "# heading\n\nmore");
    auto next = markdown("Text\n___\nHeading\n===\n- - -\n$$a^2$$\nNext");
    check(next.size() == 6 && next[0].plain() == "Text" && next[1].type == "rule");
    check(next[2].type == "heading" && next[3].type == "rule");
    check(next[4].type == "math" && next[5].plain() == "Next");
    auto indented = markdown("    alpha()\n\n    $$x$$\nAfter");
    check(indented.size() == 2 && indented[0].type == "code" && indented[1].plain() == "After");
    check(indented[0].plain() == "alpha()\n\n$$x$$");
    check(markdown("> One\n>\n> Two").front().plain() == "One\n\nTwo");
}

void inlineMarks() {
    auto p = markdown("**strong** *slant* ~~strike~~ `code` $x^2$ [[山野手记]] [[Book/Note.md|Label]]"
                      " [anchor](#%E7%9B%AE%E5%BD%95) ![图](./images/%E4%B8%AD%20A.png)").front();
    check(run(p, "strong").bold && run(p, "slant").italic && run(p, "strike").strike);
    check(run(p, "code").code && run(p, "x²").math);
    check(run(p, "山野手记").link == "[[山野手记]]" && run(p, "Label").link == "[[Book/Note.md]]");
    check(run(p, "anchor").link == "#目录");
    check(run(p, "图").image == "images/中 A.png");
    check(markdown("![](foo.gif)").front().runs.at(0).image == "foo.gif");
    check(markdown("![A](pics/A&amp;B.png)").front().runs.at(0).image == "pics/A&B.png");
    auto nested = markdown("**A _B_ C** D").front();
    check(run(nested, "B").bold && run(nested, "B").italic);
    check(!run(nested, " D").bold && !run(nested, " D").italic);
    check(markdown("a &amp; b &#x1F642; &#20013;").front().plain() == "a & b 🙂 中");
    check(decodeEntity("&#xD800;") == "�" && decodeEntity("&#x123Z;") == "&#x123Z;");
    check(decodeEntity("&not-an-entity;") == "&not-an-entity;");
}

void listsAndTables() {
    const auto list = markdown("- [x] Done\n- [ ] Pending\n  1. Child\n  2. More\n\n3. Three\n4. Four");
    check(list.size() == 2 && list[0].type == "list" && list[1].type == "list");
    check(list[0].plain() == "☑ Done\n☐ Pending\n   1. Child\n   2. More");
    check(list[1].plain() == "3. Three\n4. Four");
    auto b = markdown("| A | B |\n| :- | --: |\n| **bold** | |\n| | 2 |").front();
    check(b.type == "table" && b.columns == 2);
    check(b.plain() == "A\tB\nbold\t\n\t2");
    check(run(b, "B").row == 0 && run(b, "B").column == 1 && run(b, "B").bold);
    check(run(b, "bold").bold && run(b, "bold").row == 1 && run(b, "bold").column == 0);
    check(!run(b, "2").bold && run(b, "2").row == 2);
}

void diagramsAndMath() {
    // Same milestone as docs/demo.md, independent of the test working directory.
    const string source = R"md($$
\frac{9}{12} \times 100\% = 75\%
$$

```JavaScript
const progress = Math.round(9 / 12 * 100)
console.log("完成") // 75%
```

```mermaid
flowchart LR
    A["任务 Tasks · 12"] --> B["已完成 Done · 9"]
    A --> C["待完成 To do · 3"]
```)md";
    const auto blocks = markdown(source);
    check(blocks.size() == 3);
    check(blocks[0].type == "math" && blocks[0].plain() == "9⁄12 × 100% = 75%");
    check(blocks[1].type == "code" && blocks[1].language == "javascript");
    check(run(blocks[1], "const").token == "keyword");
    check(run(blocks[1], "round").token == "function" && run(blocks[1], "9").token == "number");
    check(run(blocks[1], "\"完成\"").token == "string" && run(blocks[1], "// 75%").token == "comment");
    check(blocks[2].type == "diagram" && blocks[2].language == "mermaid");
    auto graph = flowchart(blocks[2].plain());
    check(!graph.vertical && graph.labels.size() == 3 && graph.edges.size() == 2);
    check(graph.labels[0] == "任务 Tasks · 12" && graph.labels[1] == "已完成 Done · 9");
    check(graph.edges[1] == std::make_pair(0, 2));
    check(graph.edgeLabels.size() == graph.edges.size() && graph.edgeLabels.front().empty());
    graph = flowchart("graph TD; A(Ready) --> B{OK} --> C[Done]");
    check(graph.vertical && graph.labels.size() == 3 && graph.edges[1] == std::make_pair(1, 2));
    check(flowchart("sequenceDiagram\nA->>B: hello").labels.empty());
    check(flowchart("graph LR; A[missing").labels.empty());
    check(flowchart("graph XY; A --> B").labels.empty());
    check(flowchart("graph LR; A -->").labels.empty());
    check(flowchart("%%{init: {}}%%\ngraph LR; A --> B").labels.empty());
    graph = flowchart("flowchart BT\nA --> B");
    check(graph.vertical && graph.labels[0] == "B" && graph.edges[0] == std::make_pair(1, 0));
    graph = flowchart(R"md(flowchart TD
    step-1([Start]) --> test{Ready?}
    test -- Yes --> run[[Execute]]
    test -. Retry .-> step-1
    run -->|Save| store[(Data)]
    store ==> final((Done))
    )md");
    check(graph.labels.size() == 5 && graph.edges.size() == 5 && graph.edgeLabels.size() == 5);
    check(graph.labels[0] == "Start" && graph.labels[3] == "Data" && graph.labels[4] == "Done");
    check(graph.edgeLabels[1] == "Yes" && graph.edgeLabels[2] == "Retry" && graph.edgeLabels[3] == "Save");
    graph = flowchart("graph LR; A & B --> C & D; D <--> E[\"x]y &amp; z\"]");
    check(graph.labels.size() == 5 && graph.edges.size() == 6 && graph.labels.back() == "x]y & z");
    check(graph.edges.back() == std::make_pair(4, 3));
    check(mathText("\\sqrt{a^2+b^2} \\leq \\pi") == "√(a²+b²) ≤ π");
    check(mathText("x_{12} + \\alpha^n") == "x₁₂ + αⁿ");
    check(mathText("\\frac {a+b} {c}") == "(a+b)⁄c");
    check(mathText("\\sum_{k=1}^{n+1} k") == "∑ₖ₌₁ⁿ⁺¹ k");
    check(mathText("\\forall x \\in \\mathbb{R}") == "∀ x ∈ ℝ");
    check(mathText("\\sqrt[3]{x^3} = x") == "∛(x³) = x");
    check(mathText("\\begin{bmatrix}a&b\\\\c&d\\end{bmatrix}") == "[a  b]\n[c  d]");
    check(mathText("\\frac{x") == "\\frac{x");
    check(mathText("\\begin{unknown}x\\end{unknown}") == "\\begin{unknown}x\\end{unknown}");
    auto deep = string(100, '{') + "x" + string(100, '}');
    check(mathText(deep) == deep);
}

void boundaries() {
    const string literal = "<FONT color=\"red\">title</FONT>\n<script>local()</script>";
    check(markdown(literal).front().plain() == literal);
    check(decodeURL("%E6%B5%8B%E8%AF%95%20A") == "测试 A");
    check(decodeURL("%2X%") == "%2X%" && decodeURL("%FF") == "%FF");
    for (string path : {"/a.png", "../a.png", "a/%2E%2e/b.png", "https://example.org/a.png",
                        "file:///a.png", "C:%5Ca.png", "a%00.png", "a/%2Fb.png"}) {
        auto p = markdown("![alt](" + path + ")").front();
        check(p.plain() == "alt" && p.runs.at(0).image.empty());
    }
    check(markdown("~~~js\n/\n~~~").front().plain() == "/");
    check(markdown("~~~js\nreturn\n~~~").front().plain() == "return");
    check(markdown("~~~js\n\n~~~").front().plain().empty());
    auto giant = string(256 * 1024 + 1, '0');
    auto code = markdown("~~~text\n" + giant + "\n~~~").front();
    check(code.runs.size() == 1 && code.plain() == giant);
    auto many = string("flowchart LR\n");
    for (int i = 0; i < 120; ++i)
        many += "A" + std::to_string(i) + "\n";
    check(flowchart(many).labels.empty());
}
} // namespace

int main() {
    offsets();
    inlineMarks();
    listsAndTables();
    diagramsAndMath();
    boundaries();
    std::cout << "Markdown tests passed\n";
}
