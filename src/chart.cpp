#include "chart.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace aurora {
namespace {
using View = std::string_view;
using Lines = std::vector<View>;

View trim(View s) {
    auto first = s.find_first_not_of(" \t\r");
    return first == s.npos ? View{} : s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

bool keyword(View &s, View word) {
    if (s.substr(0, word.size()) != word)
        return false;
    auto rest = s.substr(word.size());
    if (!rest.empty() && rest.front() != ' ' && rest.front() != '\t' && rest.front() != ':')
        return false;
    s = trim(rest);
    if (!s.empty() && s.front() == ':')
        s = trim(s.substr(1));
    return true;
}

struct Drawing {
    double width;
    Chart result;
    void shape(const char *type, double x, double y, double w, double h, int color, string text = {}) {
        result.shapes.push_back({type, x, y, w, h, color, std::move(text)});
    }
    double heading(View title) {
        if (title.empty())
            return 8;
        shape("text", 4, 4, width - 8, 26, -1, string(title));
        return 38;
    }
    Chart finish(double height) {
        // Bound bitmap size as well as the number of primitives.
        if (height * width > 4'000'000)
            return {};
        result.height = height;
        return std::move(result);
    }
};

// Mermaid pie values are nonnegative decimals. Parsing digit by digit avoids
// host decimal separators, exponent overflow and special values such as NaN.
bool amount(View s, double &value) {
    if (s.empty() || s.size() > 24)
        return false;
    double scale = 1;
    value = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '.' && scale == 1 && i && i + 1 < s.size())
            scale = 0.1;
        else if (c < '0' || c > '9')
            return false;
        else if (scale == 1)
            value = value * 10 + (c - '0');
        else {
            value += scale * (c - '0');
            scale *= 0.1;
        }
    }
    return true;
}

Chart pie(const Lines &lines, Drawing &d) {
    struct Item { View name, text; double value; };
    std::vector<Item> items;
    View title;
    double total = 0;
    bool showData = false;
    for (auto line : lines) {
        if (keyword(line, "showData"))
            showData = true;
        if (line.empty())
            continue;
        if (keyword(line, "title")) {
            title = line;
            continue;
        }
        auto quote = line.find('"', 1);
        if (line.front() != '"' || quote == line.npos || items.size() >= 32)
            return {};
        auto name = trim(line.substr(1, quote - 1));
        auto suffix = trim(line.substr(quote + 1));
        if (name.empty() || suffix.empty() || suffix.front() != ':')
            return {};
        auto text = trim(suffix.substr(1));
        double value;
        if (!amount(text, value))
            return {};
        items.push_back({name, text, value});
        total += value;
    }
    if (total <= 0)
        return {};

    double top = d.heading(title), rows = items.size() * 26.;
    bool side = d.width >= 410;
    double radius = std::min(106., d.width * (side ? .22 : .42));
    double height = side ? std::max(2 * radius, rows) : 2 * radius + 12 + rows;
    double cx = side ? radius + 8 : d.width / 2;
    double cy = top + (side ? height / 2 : radius);
    double x = side ? radius * 2 + 24 : 8, y = top + (side ? (height - rows) / 2 : radius * 2 + 12);
    for (size_t i = 0; i < items.size(); ++i) {
        auto &item = items[i];
        double portion = item.value / total;
        if (portion > 0)
            d.shape("slice", cx, cy, radius, 360 * portion, int(i));
        auto label = string(item.name);
        if (showData)
            label += " (" + string(item.text) + ")";
        d.shape("box", x, y + 6, 14, 14, int(i));
        d.shape("text", x + 18, y, d.width - x - 72, 26, -1, label);
        d.shape("text", d.width - 52, y, 48, 26, -2, std::to_string(std::lround(100 * portion)) + "%");
        y += 26;
    }
    return d.finish(top + height + 8);
}

struct Participant {
    View id, name;
    bool actor;
};

struct Message {
    int from, to;
    View arrow, text;
};

Chart sequence(const Lines &lines, Drawing &d) {
    std::vector<Participant> people;
    std::vector<Message> messages;
    View title;
    bool numbered = false;
    auto person = [&](View id) {
        if (id.empty() || id.find_first_of(" \t:<>") != id.npos)
            return -1;
        for (size_t i = 0; i < people.size(); ++i)
            if (people[i].id == id)
                return int(i);
        if (people.size() >= 16)
            return -1;
        people.push_back({id, id, false});
        return int(people.size()) - 1;
    };
    for (auto line : lines) {
        if (line.empty())
            continue;
        if (keyword(line, "title")) {
            title = line;
            continue;
        }
        if (line == "autonumber") {
            numbered = true;
            continue;
        }
        bool actor = keyword(line, "actor");
        if (actor || keyword(line, "participant")) {
            auto id = line.substr(0, line.find_first_of(" \t"));
            auto alias = trim(line.substr(id.size()));
            int i = person(id);
            if (i < 0 || (!alias.empty() && (!keyword(alias, "as") || alias.empty())))
                return {};
            people[i] = {id, alias.empty() ? id : alias, actor};
            continue;
        }

        auto colon = line.find(':');
        if (colon == line.npos || messages.size() >= 64)
            return {};
        auto route = line.substr(0, colon);
        View arrow;
        size_t pos = 0;
        for (View candidate : {"-->>", "->>", "-->", "->", "--x", "-x", "--)", "-)"}) {
            pos = route.find(candidate);
            if (pos != route.npos) {
                arrow = candidate;
                break;
            }
        }
        if (arrow.empty())
            return {};
        auto destination = trim(route.substr(pos + arrow.size()));
        if (!destination.empty() && (destination.front() == '+' || destination.front() == '-'))
            destination = trim(destination.substr(1));
        int from = person(trim(route.substr(0, pos)));
        int to = person(destination);
        if (from < 0 || to < 0)
            return {};
        messages.push_back({from, to, arrow, trim(line.substr(colon + 1))});
    }
    if (people.empty() || d.width < 54 * people.size())
        return {};
    double lane = d.width / people.size();
    auto x = [lane](int i) { return (i + .5) * lane; };
    double top = d.heading(title);
    bool actors = std::any_of(people.begin(), people.end(), [](auto &p) { return p.actor; });
    double header = top + (actors ? 64 : 36);
    double bottom = header + 10;
    for (auto &m : messages)
        bottom += m.from == m.to ? 62 : 46;
    for (size_t i = 0; i < people.size(); ++i) {
        auto &p = people[i];
        double cx = x(int(i)), w = std::min(170., lane - 8);
        if (p.actor) {
            d.shape("box", cx - 6, top, 12, 12, int(i));
            d.shape("line", cx, top + 12, 0, 14, int(i));
            d.shape("line", cx - 12, top + 18, 24, 0, int(i));
            for (int sign : {-1, 1})
                d.shape("line", cx, top + 26, sign * 10., 11, int(i));
            d.shape("text", cx - w/2, top + 39, w, 24, -1, string(p.name));
        } else {
            d.shape("box", cx - w/2, header - 36, w, 36, int(i));
            d.shape("text", cx - w/2, header - 36, w, 36, -1, string(p.name));
        }
        if (!messages.empty()) {
            d.shape("dash", cx, header, 0, bottom - header, -2);
            d.shape("box", cx - w/2, bottom, w, 32, int(i));
            d.shape("text", cx - w/2, bottom, w, 32, -1, string(p.name));
        }
    }
    double y = header;
    unsigned number = 0;
    for (auto &m : messages) {
        const char *stroke = m.arrow[1] == '-' ? "dash" : "line";
        double a = x(m.from), b = x(m.to);
        bool self = m.from == m.to;
        double center = (a + b) / 2;
        double width = std::min(d.width - 8, (self ? lane : std::abs(a - b)) - 10);
        auto label = numbered ? std::to_string(++number) + ". " + string(m.text) : string(m.text);
        d.shape("text", center - width/2, y + 2, width, 24, -1, label);
        y += 30;
        if (self) {
            double loop = std::min(45., lane * .4);
            d.shape(stroke, a, y, loop, 0, m.from);
            d.shape(stroke, a + loop, y, 0, 16, m.from);
            a += loop;
            y += 16;
        }
        d.shape(stroke, a, y, b - a, 0, m.from);
        double back = b > a ? -7 : 7;
        for (int sign : {-1, 1}) {
            if (m.arrow.back() == 'x')
                d.shape("line", b - 4, y - sign * 4, 8, sign * 8, m.from);
            else
                d.shape("line", b, y, back, sign * 4., m.from);
        }
        y += 16;
    }
    return d.finish(messages.empty() ? header + 8 : bottom + 40);
}
} // namespace

Chart chart(const string &source, double width) {
    if (!std::isfinite(width) || width < 128 || width > 4096 || source.size() > 64 * 1024 ||
        source.find('\0') != source.npos)
        return {};
    Lines lines;
    View remaining = source;
    while (!remaining.empty()) {
        auto end = remaining.find('\n');
        auto line = trim(remaining.substr(0, end));
        if (line.size() > 1024 || line.substr(0, 3) == "%%{")
            return {};
        if (!line.empty() && line.substr(0, 2) != "%%")
            lines.push_back(line);
        if (end == remaining.npos)
            break;
        remaining.remove_prefix(end + 1);
    }
    if (lines.empty())
        return {};
    Drawing drawing{width, {}};
    if (keyword(lines.front(), "sequenceDiagram"))
        return sequence(lines, drawing);
    if (keyword(lines.front(), "pie"))
        return pie(lines, drawing);
    return {};
}

} // namespace aurora
