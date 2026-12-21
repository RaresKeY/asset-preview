#pragma once

// Shared by the Qt views and the freestanding WebAssembly demo.
namespace preview_core {

template<class Text, class ContainsWords>
int searchRank(const Text& name, const Text& key, const Text& identity,
               const Text& searchable, const Text& phrase, ContainsWords containsWords) {
    if (!containsWords(searchable)) return -1;
    // Most significant first. Stable sorting keeps the input order for ties.
    return (name!=phrase && key!=phrase ? 8 : 0) |
           (!name.startsWith(phrase) ? 4 : 0) |
           (!key.startsWith(phrase) ? 2 : 0) |
           (!containsWords(identity) ? 1 : 0);
}

constexpr int tileGap(int step, bool compact) {
    return compact ? 8 : step<2 ? 10 : 13;
}

constexpr int overviewColumns(int width, int step, bool compact, bool selectionOnly, int projectCards) {
    constexpr int widths[]={120,144,170,190,240,284,340,404,480};
    const int gap=tileGap(step,compact);
    const int desired=compact ? 170 : widths[step];
    int columns=(width-gap)/(desired+gap);
    if (columns<1) columns=1;
    // Keep two candidates side by side while both fit the small tile size.
    if (selectionOnly && width>=2*144+3*gap && columns<2) columns=2;
    if (projectCards>0 && projectCards<columns && width<=projectCards*500LL) columns=projectCards;
    return columns;
}

constexpr int projectColumns(int width, int count, int density) {
    int columns=(width+8)/(220+8);
    if (columns<1) return 1;
    if (density>0) return density<columns ? density : columns;
    int side=1;
    while (side<columns && 1LL*side*side<count) ++side;
    return side;
}

constexpr double fitScale(int width, int height, int imageWidth, int imageHeight) {
    const double x=double(width)/imageWidth, y=double(height)/imageHeight;
    return x<y ? x : y;
}

constexpr double zoomLevel(double zoom, double factor) {
    const double next=zoom*factor;
    return next<0.05 ? 0.05 : next>32.0 ? 32.0 : next;
}

constexpr double anchoredPan(double pan, double extent, double anchor, double ratio) {
    const double offset=anchor-extent/2;
    return (offset-(offset-pan*extent)*ratio)/extent;
}

}
