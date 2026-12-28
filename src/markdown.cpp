#include "markdown.hpp"
#include <md4c/md4c.h>
extern "C" {
#include <md4c/entity.h>
}
#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>
#include <string_view>
#include <unordered_set>
namespace aurora {
using std::string_view;
namespace {
string_view trim(string_view s) {
    size_t a = s.find_first_not_of(" \t\n\r");
    return a == s.npos ? string_view{} : s.substr(a, s.find_last_not_of(" \t\n\r") - a + 1);
}
bool begins(string_view v, string_view p) { return v.substr(0, p.size()) == p; }
string decode(string_view v) {
    if (v.find('%') == v.npos)
        return string(v);
    string result;
    result.reserve(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '%' && i + 2 < v.size()) {
            unsigned n = 0;
            auto parsed = std::from_chars(v.data() + i + 1, v.data() + i + 3, n, 16);
            if (parsed.ec == std::errc{} && parsed.ptr == v.data() + i + 3) {
                result += char(n);
                i += 2;
                continue;
            }
        }
        result += v[i];
    }
    // A percent-encoded URL can contain invalid UTF-8 even when the note
    // itself is valid. Never hand an invalid string to the native text APIs.
    try {
        (void)Json(result).dump();
    } catch (const Json::type_error &) {
        return string(v);
    }
    return result;
}
bool localImage(string_view path) {
    if (path.empty() || path.size() > 1024 || path.front() == '/' || path.back() == '/' ||
        path.find_first_of(":\\\r\n") != path.npos || path.find('\0') != path.npos)
        return false;
    while (!path.empty()) {
        auto slash = path.find('/');
        auto part = path.substr(0, slash);
        if (part.empty() || part == "." || part == "..")
            return false;
        if (slash == path.npos)
            break;
        path.remove_prefix(slash + 1);
    }
    return true;
}
string unicode(unsigned u) {
    if (!u || (u >= 0xd800 && u <= 0xdfff) || u > 0x10ffff)
        return "�";
    if (u < 128)
        return string(1, char(u));
    string r;
    if (u >= 0x10000)
        r += char(240 | (u >> 18));
    if (u >= 0x800)
        r += char((u >= 0x10000 ? 128 : 224) | ((u >> 12) & 63));
    r += char((u >= 0x800 ? 128 : 192) | ((u >> 6) & 63));
    r += char(128 | (u & 63));
    return r;
}
string entity(string_view s) {
    if (begins(s, "&#") && s.size() > 3) {
        unsigned u = 0;
        bool hex = s[2] == 'x' || s[2] == 'X';
        auto last = s.data() + s.size() - 1;
        auto result = std::from_chars(s.data() + 2 + hex, last, u, hex ? 16 : 10);
        if (result.ec == std::errc{} && result.ptr == last)
            return unicode(u);
    } else if (auto e = entity_lookup(s.data(), s.size())) {
        return unicode(e->codepoints[0]) + (e->codepoints[1] ? unicode(e->codepoints[1]) : "");
    }
    return string(s);
}
struct Reader {
    // Extremely wide, sparse tables and densely nested inline markup can
    // otherwise generate many more formatting records than input bytes.
    static constexpr size_t runLimit = 100000;
    Block &b;
    explicit Reader(Block &block) : b(block) {}
    Run style;
    int row = -1, column = -1;
    std::vector<int> counters;
    std::vector<Run> stack;
    size_t imageAt = 0;
    string code;
    void emit(string s) {
        style.text = std::move(s);
        b.runs.push_back(style);
        style.text.clear();
    }
    static int enter(MD_BLOCKTYPE t, void *d, void *p) {
        auto &v = *(Reader *)p;
        auto &b = v.b;
        if (b.runs.size() >= runLimit)
            return 1;
        if (b.type.empty()) {
            switch (t) {
            case MD_BLOCK_DOC:
                return 0;
            case MD_BLOCK_H:
                b.type = "heading";
                b.level = ((MD_BLOCK_H_DETAIL *)d)->level;
                break;
            case MD_BLOCK_HR:
                b.type = "rule";
                v.emit("────────");
                break;
            case MD_BLOCK_CODE: {
                auto lang = ((MD_BLOCK_CODE_DETAIL *)d)->lang;
                if (lang.size)
                    b.language.assign(lang.text, lang.size);
                for (char &c : b.language)
                    c = char(std::tolower((unsigned char)c));
                b.type = b.language == "mermaid" ? "diagram" : "code";
                break;
            }
            case MD_BLOCK_TABLE:
                b.type = "table";
                b.columns = ((MD_BLOCK_TABLE_DETAIL *)d)->col_count;
                if (b.columns < 1 || b.columns > 256)
                    return 1;
                break;
            case MD_BLOCK_QUOTE:
                b.type = "quote";
                break;
            case MD_BLOCK_UL:
            case MD_BLOCK_OL:
                b.type = "list";
                break;
            default:
                b.type = "paragraph";
            }
        }
        if ((t == MD_BLOCK_P || t == MD_BLOCK_H) && b.type == "quote" &&
            !b.runs.empty() && v.counters.empty())
            v.emit("\n\n");
        if (t == MD_BLOCK_UL || t == MD_BLOCK_OL)
            v.counters.push_back(t == MD_BLOCK_UL ? -1 : (int)((MD_BLOCK_OL_DETAIL *)d)->start);
        if (t == MD_BLOCK_LI && !v.counters.empty()) {
            auto item = (MD_BLOCK_LI_DETAIL *)d;
            int &n = v.counters.back();
            string bullet = item->is_task ? (item->task_mark == ' ' ? "☐ " : "☑ ")
                            : n >= 0      ? std::to_string(n++) + ". "
                                          : "•  ";
            v.emit((b.runs.empty() ? "" : "\n") +
                   string(std::min<size_t>(v.counters.size() - 1, 24) * 3, ' ') + bullet);
        }
        if (t == MD_BLOCK_TR) {
            ++v.row;
            v.column = -1;
        }
        if (t == MD_BLOCK_TH || t == MD_BLOCK_TD) {
            v.style.row = v.row;
            v.style.column = ++v.column;
            v.style.bold = t == MD_BLOCK_TH;
            v.emit(""); // keep empty cells addressable
        }
        return 0;
    }
    static int leave(MD_BLOCKTYPE t, void *, void *p) {
        auto &v = *(Reader *)p;
        if (t == MD_BLOCK_UL || t == MD_BLOCK_OL)
            v.counters.pop_back();
        if (t == MD_BLOCK_TH || t == MD_BLOCK_TD)
            v.style = {};
        return 0;
    }
    static int span(MD_SPANTYPE t, void *d, void *p) {
        auto &v = *(Reader *)p;
        if (v.stack.size() > 256)
            return 1;
        v.stack.push_back(v.style);
        auto &r = v.style;
        auto str = [](MD_ATTRIBUTE a) {
            if (!a.size || a.size > 4096)
                return string{};
            string result;
            for (size_t i = 0; a.substr_offsets[i] < a.size; ++i) {
                string_view part(a.text + a.substr_offsets[i], a.substr_offsets[i + 1] - a.substr_offsets[i]);
                if (a.substr_types[i] == MD_TEXT_ENTITY)
                    result += entity(part);
                else if (a.substr_types[i] == MD_TEXT_NULLCHAR)
                    result += "�";
                else
                    result += part;
            }
            return result;
        };
        switch (t) {
        case MD_SPAN_STRONG:
            r.bold = true;
            break;
        case MD_SPAN_EM:
            r.italic = true;
            break;
        case MD_SPAN_DEL:
            r.strike = true;
            break;
        case MD_SPAN_CODE:
            r.code = true;
            break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            r.math = true;
            break;
        case MD_SPAN_A:
            r.link = str(((MD_SPAN_A_DETAIL *)d)->href);
            if (begins(r.link, "#"))
                r.link = decode(r.link);
            break;
        case MD_SPAN_WIKILINK:
            r.link = "[[" + str(((MD_SPAN_WIKILINK_DETAIL *)d)->target) + "]]";
            break;
        case MD_SPAN_IMG: {
            r.image = decode(str(((MD_SPAN_IMG_DETAIL *)d)->src));
            if (begins(r.image, "./"))
                r.image.erase(0, 2);
            if (!localImage(r.image))
                r.image.clear();
            v.imageAt = v.b.runs.size();
            break;
        }
        default:
            break;
        }
        return 0;
    }
    static int close(MD_SPANTYPE t, void *, void *p) {
        auto &v = *(Reader *)p;
        if (t == MD_SPAN_IMG && v.b.runs.size() == v.imageAt)
            v.emit("");
        v.style = std::move(v.stack.back());
        v.stack.pop_back();
        return 0;
    }
    static int text(MD_TEXTTYPE t, const char *s, MD_SIZE n, void *p) {
        auto &v = *(Reader *)p;
        if (v.b.runs.size() >= runLimit)
            return 1;
        if (t == MD_TEXT_NULLCHAR) {
            s = "�";
            n = 3;
        }
        if (v.b.type == "code" || v.b.type == "diagram") {
            v.code.append(s, n);
            return 0;
        }
        string a(s, n);
        if (t == MD_TEXT_ENTITY)
            a = entity(a);
        if (t == MD_TEXT_BR || t == MD_TEXT_SOFTBR)
            a = "\n";
        if (v.style.math)
            a = mathText(a);
        v.emit(std::move(a));
        return 0;
    }
    void highlight() {
        if (!code.empty() && code.back() == '\n')
            code.pop_back();
        if (b.type == "diagram" || code.size() > 256 * 1024 || b.language.empty()) {
            emit(code);
            return;
        }
        static const std::unordered_set<string> keywords = {
            "if",      "else",    "function", "let",    "const", "var",    "return", "true",
            "false",   "null",    "async",    "await",  "new",   "class",  "public", "private",
            "void",    "auto",    "int",      "long",   "float", "double", "enum",   "namespace",
            "using",   "struct",  "char",     "try",    "catch", "switch", "break",  "continue",
            "for",     "while",   "do",       "def",    "from",  "import", "as",     "in",
            "pass",    "None",    "True",     "False",  "print", "fn",     "pub",    "interface",
            "static",  "export",  "default",  "throw",  "yield", "type",   "case",   "this",
            "extends", "package", "string",   "bool",   "func",  "val",    "select", "where",
            "and",     "or",      "not",      "include"};
        auto alpha = [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '$'; };
        for (size_t i = 0; i < code.size();) {
            size_t a = i;
            char c = code[i++];
            style.token.clear();
            if (c == '#' || (c == '/' && i < code.size() && code[i] == '/')) {
                style.token = "comment";
                while (i < code.size() && code[i] != '\n')
                    i++;
            } else if (c == '"' || c == '\'' || c == 96) {
                style.token = "string";
                while (i < code.size()) {
                    char x = code[i++];
                    if (x == '\\' && i < code.size())
                        i++;
                    else if (x == c)
                        break;
                }
            } else if (alpha(c)) {
                while (i < code.size() && alpha(code[i]))
                    i++;
                if (std::isdigit((unsigned char)c))
                    style.token = "number";
                else if (keywords.count(code.substr(a, i - a)))
                    style.token = "keyword";
                else if (i < code.size() && code[i] == '(')
                    style.token = "function";
            }
            if (style.token.empty() && !b.runs.empty() && b.runs.back().token.empty())
                b.runs.back().text.append(code, a, i - a);
            else
                emit(code.substr(a, i - a));
        }
    }
};
int listStart(string_view s) {
    if (s.size() < 2)
        return 0;
    if ((s[0] == '-' || s[0] == '*' || s[0] == '+') && (s[1] == ' ' || s[1] == '\t'))
        return 1;
    size_t i = 0;
    while (i < s.size() && i < 9 && std::isdigit((unsigned char)s[i]))
        i++;
    return i && i + 1 < s.size() && (s[i] == '.' || s[i] == ')') && (s[i + 1] == ' ' || s[i + 1] == '\t')
               ? 2
               : 0;
}
size_t fence(string_view line) {
    if (line.empty() || (line[0] != 96 && line[0] != '~'))
        return 0;
    size_t n = 0;
    while (n < line.size() && line[n] == line[0])
        ++n;
    return n >= 3 ? n : 0;
}
bool heading(string_view s) {
    size_t i = 0;
    while (i < s.size() && s[i] == '#')
        ++i;
    return i > 0 && i <= 6 && (i == s.size() || s[i] == ' ' || s[i] == '\t');
}
bool indented(string_view raw) {
    size_t spaces = 0;
    for (char c : raw) {
        if (c == '\t')
            return true;
        if (c != ' ')
            break;
        if (++spaces == 4)
            return true;
    }
    return false;
}
bool rule(string_view line) {
    if (line.empty() || (line.front() != '-' && line.front() != '*' && line.front() != '_'))
        return false;
    int count = 0;
    for (char c : line) {
        if (c == line.front())
            ++count;
        else if (c != ' ' && c != '\t')
            return false;
    }
    return count >= 3;
}
bool displayMath(string_view line) {
    return line.size() >= 4 && begins(line, "$$") && line.substr(line.size() - 2) == "$$";
}
Block parseBlock(const string &src, size_t a, size_t z) {
    Block b;
    b.start = a;
    b.end = z;
    auto raw = string_view(src).substr(a, z - a);
    auto body = trim(raw);
    if (!indented(raw) && displayMath(body)) {
        b.type = "math";
        Run r;
        r.math = true;
        r.text = mathText(string(trim(body.substr(2, body.size() - 4))));
        b.runs.push_back(r);
        return b;
    }
    Reader v{b};
    MD_PARSER parser{};
    parser.flags = MD_FLAG_TABLES | MD_FLAG_TASKLISTS | MD_FLAG_STRIKETHROUGH |
                   MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_WIKILINKS | MD_FLAG_LATEXMATHSPANS |
                   MD_FLAG_NOHTML;
    parser.enter_block = Reader::enter;
    parser.leave_block = Reader::leave;
    parser.enter_span = Reader::span;
    parser.leave_span = Reader::close;
    parser.text = Reader::text;
    if (md_parse(src.data() + a, MD_SIZE(z - a), &parser, &v) || b.type.empty()) {
        b.type = "paragraph";
        b.columns = b.level = 0;
        b.language.clear();
        b.runs.clear();
        v.style = {};
        v.emit(src.substr(a, z - a));
    } else if (b.type == "code" || b.type == "diagram")
        v.highlight();
    return b;
}
} // namespace
string decodeURL(string_view value) { return decode(value); }
string decodeEntity(string_view value) {
    if (value.size() < 3 || value.front() != '&' || value.back() != ';')
        return string(value);
    return entity(value);
}

std::vector<Block> markdown(const string &source) {
    // Blocks own half-open ranges, so edits leave surrounding blank lines untouched.
    std::vector<Block> blocks;
    string_view all = source;
    for (size_t a = 0; a < all.size();) {
        auto lineEnd = [&](size_t p) { return std::min(all.size(), all.find('\n', p)); };
        size_t z = lineEnd(a);
        auto firstLine = all.substr(a, z - a);
        auto first = trim(firstLine);
        if (first.empty()) {
            a = z + 1;
            continue;
        }
        size_t ticks = fence(first);
        bool math = first == "$$", quote = first.front() == '>';
        auto list = listStart(first);
        if (indented(firstLine)) {
            // Blank lines inside indented code belong to the same block.
            // The last blank line belongs to neither adjoining block.
            for (size_t pos = z; pos < all.size();) {
                auto next = lineEnd(pos + 1);
                auto raw = all.substr(pos + 1, next - pos - 1);
                pos = next;
                if (trim(raw).empty())
                    continue;
                if (!indented(raw))
                    break;
                z = next;
            }
        } else if (!heading(first) && !rule(first) && !displayMath(first)) {
            while (z < all.size()) {
                size_t next = lineEnd(z + 1);
                auto raw = all.substr(z + 1, next - z - 1), s = trim(raw);
                if (ticks || math) {
                    z = next;
                    if (math ? s == "$$"
                             : fence(s) >= ticks && s.front() == first.front() &&
                                   s.find_first_not_of(first.front()) == s.npos)
                        break;
                } else {
                    if (s.empty() || heading(s) || fence(s) || begins(s, "$$") ||
                        quote != (s.front() == '>'))
                        break;
                    if (!list && !quote && (s.find_first_not_of('-') == s.npos ||
                                           s.find_first_not_of('=') == s.npos)) {
                        z = next; // Setext heading underline
                        break;
                    }
                    auto marker = listStart(s);
                    bool nested = raw.front() == ' ' || raw.front() == '\t';
                    if (rule(s) || (marker && !list) || (list && marker != list && !nested))
                        break;
                    z = next;
                }
            }
        }
        blocks.push_back(parseBlock(source, a, z));
        a = z + 1;
    }
    if (blocks.empty())
        blocks.push_back(parseBlock(source, 0, source.size()));
    return blocks;
}
string Block::plain() const {
    string result;
    int row = -1, col = -1;
    for (auto &r : runs) {
        if (r.row >= 0 && row >= 0) {
            if (row != r.row)
                result += '\n';
            else if (col != r.column)
                result += '\t';
        }
        result += r.text;
        row = r.row;
        col = r.column;
    }
    return result;
}
// Translate the common, linear subset of TeX into text that both platform
// layout engines can display. This does not evaluate macros or load packages.
namespace {
const std::map<string, string> mathSymbols = {
    {"alpha","α"}, {"beta","β"}, {"gamma","γ"}, {"delta","δ"}, {"epsilon","ε"}, {"varepsilon","ϵ"},
    {"zeta","ζ"}, {"eta","η"}, {"theta","θ"}, {"vartheta","ϑ"}, {"iota","ι"}, {"kappa","κ"},
    {"lambda","λ"}, {"mu","μ"}, {"nu","ν"}, {"xi","ξ"}, {"omicron","ο"}, {"pi","π"}, {"varpi","ϖ"},
    {"rho","ρ"}, {"varrho","ϱ"}, {"sigma","σ"}, {"varsigma","ς"}, {"tau","τ"}, {"upsilon","υ"},
    {"phi","φ"}, {"varphi","ϕ"}, {"chi","χ"}, {"psi","ψ"}, {"omega","ω"},
    {"Gamma","Γ"}, {"Delta","Δ"}, {"Theta","Θ"}, {"Lambda","Λ"}, {"Xi","Ξ"}, {"Pi","Π"},
    {"Sigma","Σ"}, {"Upsilon","Υ"}, {"Phi","Φ"}, {"Psi","Ψ"}, {"Omega","Ω"},
    {"infty","∞"}, {"times","×"}, {"div","÷"}, {"cdot","·"}, {"pm","±"}, {"mp","∓"}, {"circ","∘"},
    {"bullet","•"}, {"ast","∗"}, {"star","⋆"}, {"oplus","⊕"}, {"otimes","⊗"}, {"odot","⊙"},
    {"le","≤"}, {"leq","≤"}, {"ge","≥"}, {"geq","≥"}, {"lt","<"}, {"gt",">"}, {"ll","≪"}, {"gg","≫"},
    {"neq","≠"}, {"ne","≠"}, {"approx","≈"}, {"equiv","≡"}, {"sim","∼"}, {"simeq","≃"}, {"cong","≅"},
    {"propto","∝"}, {"perp","⊥"}, {"parallel","∥"}, {"angle","∠"}, {"triangle","△"}, {"degree","°"},
    {"rightarrow","→"}, {"to","→"}, {"leftarrow","←"}, {"gets","←"}, {"leftrightarrow","↔"},
    {"Rightarrow","⇒"}, {"Leftarrow","⇐"}, {"Leftrightarrow","⇔"}, {"implies","⇒"}, {"iff","⇔"},
    {"longrightarrow","⟶"}, {"Longrightarrow","⟹"}, {"mapsto","↦"}, {"uparrow","↑"}, {"downarrow","↓"},
    {"sum","∑"}, {"prod","∏"}, {"coprod","∐"}, {"int","∫"}, {"iint","∬"}, {"iiint","∭"},
    {"oint","∮"}, {"partial","∂"}, {"nabla","∇"}, {"prime","′"}, {"hbar","ℏ"}, {"ell","ℓ"},
    {"in","∈"}, {"notin","∉"}, {"ni","∋"}, {"emptyset","∅"}, {"varnothing","∅"}, {"forall","∀"},
    {"exists","∃"}, {"nexists","∄"}, {"cup","∪"}, {"cap","∩"}, {"bigcup","⋃"}, {"bigcap","⋂"},
    {"subset","⊂"}, {"subseteq","⊆"}, {"supset","⊃"}, {"supseteq","⊇"}, {"setminus","∖"},
    {"land","∧"}, {"lor","∨"}, {"wedge","∧"}, {"vee","∨"}, {"neg","¬"}, {"lnot","¬"},
    {"therefore","∴"}, {"because","∵"}, {"vdash","⊢"}, {"models","⊨"}, {"top","⊤"}, {"bot","⊥"},
    {"langle","⟨"}, {"rangle","⟩"}, {"lceil","⌈"}, {"rceil","⌉"}, {"lfloor","⌊"}, {"rfloor","⌋"},
    {"lbrace","{"}, {"rbrace","}"}, {"vert","|"}, {"mid","∣"}, {"Vert","‖"}, {"lVert","‖"},
    {"rVert","‖"}, {"lvert","|"}, {"rvert","|"}, {"dots","…"}, {"ldots","…"}, {"cdots","⋯"},
    {"vdots","⋮"}, {"ddots","⋱"}, {"quad","  "}, {"qquad","    "}, {"enspace"," "},
    {"sin","sin"}, {"cos","cos"}, {"tan","tan"}, {"cot","cot"}, {"sec","sec"}, {"csc","csc"},
    {"arcsin","arcsin"}, {"arccos","arccos"}, {"arctan","arctan"}, {"sinh","sinh"}, {"cosh","cosh"},
    {"tanh","tanh"}, {"log","log"}, {"ln","ln"}, {"exp","exp"}, {"lim","lim"}, {"min","min"},
    {"max","max"}, {"inf","inf"}, {"sup","sup"}, {"det","det"}, {"gcd","gcd"}, {"bmod"," mod "},
    {"text",""}, {"textbf",""}, {"textrm",""}, {"textit",""}, {"operatorname",""}, {"mathrm",""},
    {"mathit",""}, {"mathbf",""}, {"boldsymbol",""}, {"mathsf",""}, {"displaystyle",""},
    {"textstyle",""}, {"limits",""}, {"nolimits",""}, {"big",""}, {"bigl",""}, {"bigr",""}
};

string script(const string &s, char marker) {
    static const std::map<char, string> superscript = {
        {'0',"⁰"},{'1',"¹"},{'2',"²"},{'3',"³"},{'4',"⁴"},{'5',"⁵"},{'6',"⁶"},{'7',"⁷"},{'8',"⁸"},{'9',"⁹"},
        {'+',"⁺"},{'-',"⁻"},{'=',"⁼"},{'(',"⁽"},{')',"⁾"},{'a',"ᵃ"},{'b',"ᵇ"},{'c',"ᶜ"},{'d',"ᵈ"},{'e',"ᵉ"},
        {'f',"ᶠ"},{'g',"ᵍ"},{'h',"ʰ"},{'i',"ⁱ"},{'j',"ʲ"},{'k',"ᵏ"},{'l',"ˡ"},{'m',"ᵐ"},{'n',"ⁿ"},{'o',"ᵒ"},
        {'p',"ᵖ"},{'r',"ʳ"},{'s',"ˢ"},{'t',"ᵗ"},{'u',"ᵘ"},{'v',"ᵛ"},{'w',"ʷ"},{'x',"ˣ"},{'y',"ʸ"},{'z',"ᶻ"},
        {'T',"ᵀ"},{'H',"ᴴ"},{'N',"ᴺ"},{'P',"ᴾ"},{'R',"ᴿ"}};
    static const std::map<char, string> subscript = {
        {'0',"₀"},{'1',"₁"},{'2',"₂"},{'3',"₃"},{'4',"₄"},{'5',"₅"},{'6',"₆"},{'7',"₇"},{'8',"₈"},{'9',"₉"},
        {'+',"₊"},{'-',"₋"},{'=',"₌"},{'(',"₍"},{')',"₎"},{'a',"ₐ"},{'e',"ₑ"},{'h',"ₕ"},{'i',"ᵢ"},{'j',"ⱼ"},
        {'k',"ₖ"},{'l',"ₗ"},{'m',"ₘ"},{'n',"ₙ"},{'o',"ₒ"},{'p',"ₚ"},{'r',"ᵣ"},{'s',"ₛ"},{'t',"ₜ"},{'u',"ᵤ"},
        {'v',"ᵥ"},{'x',"ₓ"}};
    const auto &glyphs = marker == '^' ? superscript : subscript;
    string result;
    for (char c : s) {
        auto it = glyphs.find(c);
        if (it == glyphs.end())
            return marker + s;
        result += it->second;
    }
    return result;
}

struct Formula {
    string_view source;
    size_t pos = 0;
    bool malformed = false;

    void skipSpaces() {
        while (pos < source.size() && std::isspace((unsigned char)source[pos]))
            ++pos;
    }

    // Render common aligned equations and matrix rows as native text. Keep
    // unknown environments intact rather than dropping their content.
    string environment(int depth) {
        auto env = read(depth, true);
        auto ending = "\\end{" + env + "}";
        auto end = source.find(ending, pos);
        if (end == source.npos) {
            malformed = true;
            return {};
        }
        static const std::map<string, std::pair<string, string>> frames = {
            {"pmatrix", {"(", ")"}}, {"bmatrix", {"[", "]"}}, {"Bmatrix", {"{", "}"}},
            {"vmatrix", {"|", "|"}}, {"Vmatrix", {"‖", "‖"}}, {"matrix", {"", ""}},
            {"aligned", {"", ""}}, {"align", {"", ""}}, {"align*", {"", ""}},
            {"equation", {"", ""}}, {"equation*", {"", ""}}, {"split", {"", ""}},
            {"gathered", {"", ""}}, {"cases", {"{ ", ""}}};
        auto frame = frames.find(env);
        if (frame == frames.end()) {
            malformed = true;
            return {};
        }
        Formula contents{trim(source.substr(pos, end - pos))};
        pos = end + ending.size();
        auto text = contents.read(depth);
        if (contents.malformed)
            malformed = true;
        string result;
        std::istringstream lines(text);
        string line;
        while (std::getline(lines, line)) {
            auto row = trim(line);
            if (row.empty())
                continue;
            if (!result.empty())
                result += '\n';
            result += frame->second.first + string(row) + frame->second.second;
        }
        return result;
    }

    string command(int depth) {
        size_t start = pos;
        while (pos < source.size() && std::isalpha((unsigned char)source[pos]))
            ++pos;
        if (start == pos) {
            if (pos == source.size())
                return "\\";
            char c = source[pos++];
            switch (c) {
            case '\\': return "\n";
            case ',': case ':': case ';': return " ";
            case '!': return "";
            case '|': return "‖";
            default: return string(1, c);
            }
        }
        string name(source.substr(start, pos - start));
        auto known = mathSymbols.find(name);
        if (known != mathSymbols.end())
            return known->second;
        if (name == "left" || name == "right") {
            if (pos < source.size() && source[pos] == '.')
                ++pos;
            return {};
        }
        if (name == "begin")
            return environment(depth);
        if (name == "frac" || name == "dfrac" || name == "tfrac" || name == "binom") {
            auto a = read(depth, true);
            auto b = read(depth, true);
            auto group = [](const string &s) { return s.find_first_of(" +-/=") == s.npos ? s : "(" + s + ")"; };
            return name == "binom" ? "(" + a + " choose " + b + ")" : group(a) + "⁄" + group(b);
        }
        if (name == "sqrt") {
            skipSpaces();
            string root = "√";
            if (pos < source.size() && source[pos] == '[') {
                ++pos;
                const auto order = read(depth, false, ']');
                root = order == "3" ? "∛" : order == "4" ? "∜" : script(order, '^') + "√";
            }
            return root + "(" + read(depth, true) + ")";
        }
        if (name == "mathbb") {
            static const std::map<string, string> sets = {
                {"N","ℕ"}, {"Z","ℤ"}, {"Q","ℚ"}, {"R","ℝ"}, {"C","ℂ"}, {"H","ℍ"}, {"P","ℙ"}};
            auto x = read(depth, true);
            auto it = sets.find(x);
            return it == sets.end() ? x : it->second;
        }
        static const std::map<string, string> accents = {
            {"vec","⃗"}, {"hat","̂"}, {"bar","̄"}, {"tilde","̃"}, {"overline","̅"},
            {"underline","̲"}, {"dot","̇"}, {"ddot","̈"}};
        auto accent = accents.find(name);
        if (accent != accents.end())
            return read(depth, true) + accent->second;
        return "\\" + name;
    }

    string read(int depth, bool one = false, char end = 0) {
        if (depth > 40) {
            malformed = true;
            return {};
        }
        if (one)
            skipSpaces();
        string out;
        while (pos < source.size() && !malformed) {
            unsigned char c = source[pos++];
            if (end && c == end)
                return out;
            if (c == '{')
                out += read(depth + 1, false, '}');
            else if (c == '}')
                malformed = true;
            else if (c == '\\')
                out += command(depth + 1);
            else if (c == '^' || c == '_')
                out += script(read(depth + 1, true), char(c));
            else if (c == '&')
                out += "  ";
            else {
                out += char(c);
                while (pos < source.size() && (source[pos] & 0xc0) == 0x80)
                    out += source[pos++];
            }
            if (one)
                return out;
        }
        if (one || end)
            malformed = true;
        return out;
    }
};
} // namespace

string mathText(const string &latex) {
    Formula formula{latex};
    string result = formula.read(0);
    return formula.malformed ? latex : result;
}

namespace {
// Interpret graph structure and plain labels only. No HTML, directives,
// styling instructions, or event handlers reach the platform renderer.
struct Flowchart {
    Diagram graph;
    std::map<string, int> ids;
    bool reverse = false;

    static bool take(string_view &s, string_view prefix) {
        if (!begins(s, prefix))
            return false;
        s = trim(s.substr(prefix.size()));
        return true;
    }

    static string label(string_view s) {
        s = trim(s);
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
            s = s.substr(1, s.size() - 2);
        string result;
        for (size_t i = 0; i < s.size();) {
            auto part = s.substr(i);
            if (begins(part, "<br>") || begins(part, "<br/>") || begins(part, "<br />")) {
                result += ' ';
                i += part.find('>') + 1;
            } else if (part[0] == '&' && part.substr(0, 34).find(';') != part.npos) {
                auto len = part.find(';') + 1;
                result += entity(part.substr(0, len));
                i += len;
            } else {
                result += s[i++];
            }
        }
        return result;
    }

    bool header(string_view &s) {
        auto word = s.substr(0, s.find_first_of(" \t;"));
        if (word != "graph" && word != "flowchart")
            return false;
        s = trim(s.substr(word.size()));
        auto axis = s.substr(0, s.find_first_of(" \t;"));
        graph.vertical = axis.empty() || axis == "TB" || axis == "TD" || axis == "BT";
        if (!graph.vertical && axis != "LR" && axis != "RL")
            return false;
        reverse = axis == "RL" || axis == "BT";
        s = trim(s.substr(axis.size()));
        return true;
    }

    static size_t idLength(string_view s) {
        size_t n = 0;
        while (n < s.size()) {
            auto c = (unsigned char)s[n];
            if (c == '-' && n && !begins(s.substr(n), "--") && !begins(s.substr(n), "-.")) {
                ++n;
                continue;
            }
            if (!std::isalnum(c) && c != '_' && c != '.' && c < 128)
                break;
            ++n;
        }
        return n;
    }

    // Preserve a node's ID across repeated references and label changes.
    // The native views use one box shape for all supported delimiters.
    bool node(string_view &s, std::vector<int> &group) {
        auto len = idLength(s);
        if (!len || len > 1024 || group.size() >= 100)
            return false;
        string id(s.substr(0, len));
        s = trim(s.substr(len));
        auto [it, added] = ids.try_emplace(id, int(ids.size()));
        if (ids.size() > 100)
            return false;
        if (added)
            graph.labels.push_back(id);
        group.push_back(it->second);

        static constexpr std::pair<string_view, string_view> shapes[] = {
            {"(((", ")))"}, {"((", "))"}, {"([", "])"}, {"[(", ")]"},
            {"[[", "]]"}, {"{{", "}}"}, {"[", "]"}, {"(", ")"}, {"{", "}"}, {">", "]"}};
        for (auto [open, close] : shapes) {
            if (!take(s, open))
                continue;
            auto start = size_t{0};
            if (begins(s, "\"")) {
                auto quote = s.find('"', 1);
                if (quote == s.npos)
                    return false;
                start = quote + 1;
            }
            auto end = s.find(close, start);
            if (end == s.npos || end > 4096)
                return false;
            auto text = trim(s.substr(0, end));
            if (open == "[" && text.size() >= 2 &&
                (text.front() == '/' || text.front() == '\\') &&
                (text.back() == '/' || text.back() == '\\'))
                text = text.substr(1, text.size() - 2);
            graph.labels[it->second] = label(text);
            s = trim(s.substr(end + close.size()));
            break;
        }
        if (take(s, ":::")) {
            auto className = idLength(s);
            if (!className)
                return false;
            s = trim(s.substr(className));
        }
        return true;
    }

    static bool connector(string_view &s, string &text, bool &both) {
        both = take(s, "<");
        bool direct = false;
        for (auto arrow : {"-.->", "-.-", "-->", "---", "==>", "==="}) {
            if (take(s, arrow)) {
                direct = true;
                break;
            }
        }
        if (!direct) {
            // Infix label, e.g. A -- Yes --> B or A -. Retry .-> B
            string_view end;
            if (take(s, "--"))
                end = "-->";
            else if (take(s, "-."))
                end = ".->";
            else if (take(s, "=="))
                end = "==>";
            else
                return false;
            auto at = s.find(end);
            if (at == s.npos || at > 1024)
                return false;
            text = label(s.substr(0, at));
            s = trim(s.substr(at + end.size()));
        } else if (take(s, "|")) {
            auto at = s.find('|');
            if (at == s.npos || at > 1024)
                return false;
            text = label(s.substr(0, at));
            s = trim(s.substr(at + 1));
        }
        return true;
    }

    bool statement(string_view &s) {
        std::vector<int> previous;
        string text;
        bool both = false;
        for (;;) {
            std::vector<int> group;
            do {
                if (!node(s, group))
                    return false;
            } while (take(s, "&"));
            for (int from : previous) {
                for (int to : group) {
                    if (graph.edges.size() + (both ? 2 : 1) > 200)
                        return false;
                    graph.edges.emplace_back(from, to);
                    graph.edgeLabels.push_back(text);
                    if (both) {
                        graph.edges.emplace_back(to, from);
                        graph.edgeLabels.emplace_back();
                    }
                }
            }
            if (s.empty() || s.front() == ';' || begins(s, "%%"))
                return true;
            previous = std::move(group);
            text.clear();
            if (!connector(s, text, both))
                return false;
        }
    }
};
} // namespace

Diagram flowchart(const string &src) {
    Flowchart reader;
    bool started = false;
    std::istringstream lines(src);
    string line;
    while (std::getline(lines, line)) {
        auto s = trim(line);
        if (begins(s, "%%{"))
            return {};
        if (s.empty() || begins(s, "%%"))
            continue;
        if (!started) {
            if (!reader.header(s))
                return {};
            started = true;
        }
        while (!s.empty() && !begins(s, "%%")) {
            if (Flowchart::take(s, ";"))
                continue;
            if (begins(s, "classDef ") || begins(s, "style ") || begins(s, "linkStyle ") ||
                begins(s, "class ") || begins(s, "subgraph ") || begins(s, "direction ") || s == "end")
                break;
            if (!reader.statement(s))
                return {};
        }
    }
    auto &graph = reader.graph;
    if (reader.reverse) {
        std::reverse(graph.labels.begin(), graph.labels.end());
        const int last = int(graph.labels.size()) - 1;
        for (auto &[a, b] : graph.edges) {
            a = last - a;
            b = last - b;
        }
    }
    return std::move(graph);
}
} // namespace aurora
