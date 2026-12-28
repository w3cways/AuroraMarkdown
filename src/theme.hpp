#pragma once

namespace aurora {

struct Theme {
    const char *zh, *en, *bg, *fg, *accent;
};

inline constexpr Theme themes[] = {
    {"极光晨曦", "Daybreak", "#ffffff", "#14203b", "#007e79"},
    {"海盐", "Sea salt", "#f6fbff", "#15354c", "#0969bd"},
    {"晨雾", "Mist", "#f8fafc", "#293548", "#4963ae"},
    {"丁香", "Lilac", "#fbf8ff", "#372748", "#8550bb"},
    {"樱粉", "Sakura", "#fff8fa", "#522b37", "#b2386d"},
    {"杏仁", "Almond", "#fff9ef", "#493523", "#a25922"},
    {"羊皮纸", "Paper", "#faf5e7", "#393329", "#74602d"},
    {"竹青", "Bamboo", "#f7fbf5", "#26382e", "#40753b"},
    {"冰川", "Glacier", "#f1fafb", "#16373c", "#007580"},
    {"石墨", "Graphite", "#f9f9f9", "#232528", "#484e55"},
    {"极光之夜", "Aurora", "#0b1121", "#edf3ff", "#52efda"},
    {"深海", "Ocean", "#101d30", "#e3ecf9", "#69b5ff"},
    {"极夜", "Polar", "#191b2e", "#eaedff", "#9caafa"},
    {"紫晶", "Amethyst", "#251c31", "#efe5ff", "#c399fe"},
    {"蔷薇", "Rose", "#291b23", "#fff1fa", "#ff97ba"},
    {"琥珀", "Amber", "#28211a", "#fff1db", "#ffb770"},
    {"沙丘", "Dune", "#2a261e", "#ece7d9", "#efd189"},
    {"苔藓", "Moss", "#19251d", "#e3f1de", "#a7d994"},
    {"深潭", "Lagoon", "#122628", "#def4f6", "#61d7df"},
    {"曜石", "Obsidian", "#111214", "#e6e6e8", "#c5cbd2"},
};

} // namespace aurora
