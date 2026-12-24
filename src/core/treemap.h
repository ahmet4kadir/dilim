// Squarified treemap layout (Bruls, Huizing, van Wijk). Pure geometry.
#pragma once
#include <functional>
#include <vector>

#include "tree.h"

namespace atlas {

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// Splits `area` proportionally to `weights` (sorted descending, all > 0).
std::vector<RectF> squarify(const std::vector<double>& weights, RectF area);

struct TreemapCell {
    NodeRef ref;
    RectF rect;
    uint8_t depth;
    bool folder;   // folder frame (has nested cells) as opposed to a leaf
    bool rest;     // "everything else", too small to draw one by one
};

struct TreemapOptions {
    float headerHeight = 18;  // folder title strip
    float padding = 2;
    float minSide = 5;        // smaller cells are merged into a "rest" cell
    int maxDepth = 12;
    size_t maxCells = 6000;
};

// Lays out one folder. Parents precede their children in the result.
void layoutTreemap(const FileTree& tree, uint16_t treeIndex, NodeId root, RectF area, const TreemapOptions& options,
                   std::vector<TreemapCell>& out);

// Innermost cell at a point, or nullptr.
const TreemapCell* hitTest(const std::vector<TreemapCell>& cells, float x, float y);

}  // namespace atlas
