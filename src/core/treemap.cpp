#include "treemap.h"

#include <algorithm>
#include <deque>

namespace dilim {

std::vector<RectF> squarify(const std::vector<double>& w, RectF r) {
    std::vector<RectF> out;
    out.reserve(w.size());
    double total = 0;
    for (const double v : w) total += v;
    if (total <= 0 || r.w <= 0 || r.h <= 0) {
        out.resize(w.size());
        return out;
    }
    const double scale = double(r.w) * r.h / total;
    double x = r.x, y = r.y, width = r.w, height = r.h;
    size_t i = 0;
    while (i < w.size()) {
        const double side = std::max(1e-6, std::min(width, height));
        double sum = 0, worst = 1e300;
        size_t end = i;
        while (end < w.size()) {  // extend the row while the aspect ratio improves
            const double next = sum + w[end] * scale;
            const double big = w[i] * scale, small = w[end] * scale;
            const double ratio = std::max(side * side * big / (next * next), next * next / (side * side * std::max(small, 1e-9)));
            if (end > i && ratio > worst) break;
            worst = ratio;
            sum = next;
            ++end;
        }
        const double thick = sum / side;
        double pos = 0;
        for (; i < end; ++i) {
            const double len = w[i] * scale / std::max(thick, 1e-9);
            if (width >= height)
                out.push_back({float(x), float(y + pos), float(thick), float(len)});
            else
                out.push_back({float(x + pos), float(y), float(len), float(thick)});
            pos += len;
        }
        if (width >= height) {
            x += thick;
            width = std::max(0.0, width - thick);
        } else {
            y += thick;
            height = std::max(0.0, height - thick);
        }
    }
    return out;
}

void layoutTreemap(const FileTree& t, uint16_t ti, NodeId root, RectF area, const TreemapOptions& o,
                   std::vector<TreemapCell>& out) {
    struct Job {
        NodeId id;
        RectF rect;
        uint8_t depth;
    };
    // Breadth-first, so the cell budget is spent on the big picture first.
    std::deque<Job> queue{{root, area, 0}};
    const size_t limit = out.size() + o.maxCells;
    std::vector<double> weights;
    while (!queue.empty() && out.size() < limit) {
        const Job j = queue.front();
        queue.pop_front();
        RectF in = j.rect;
        if (j.depth > 0) {
            const bool header = in.w > 46 && in.h > o.headerHeight + 14;
            const float top = header ? o.headerHeight : o.padding;
            in = {in.x + o.padding, in.y + top, in.w - 2 * o.padding, in.h - top - o.padding};
        }
        if (in.w < o.minSide || in.h < o.minSide) continue;

        const auto kids = t.childrenBySize(j.id);
        const double total = double(uint64_t(t.node(j.id).alloc));
        if (total <= 0) continue;
        const double pixels = double(in.w) * in.h;
        weights.clear();
        double shown = 0;
        for (const NodeId k : kids) {
            const double a = double(uint64_t(t.node(k).alloc));
            if (a <= 0 || a / total * pixels < double(o.minSide) * o.minSide) break;
            weights.push_back(a);
            shown += a;
        }
        const size_t n = weights.size();
        if (n == 0) continue;
        const double rest = total - shown;
        // The remainder is not in sorted order, but it is laid out last on
        // purpose so it always ends up in the corner.
        if (rest / total * pixels >= 1) weights.push_back(rest);
        const auto rects = squarify(weights, in);
        for (size_t i = 0; i < rects.size(); ++i) {
            if (i >= n) {
                out.push_back({{ti, j.id}, rects[i], uint8_t(j.depth + 1), false, true});
                continue;
            }
            const NodeId k = kids[i];
            const RectF& r = rects[i];
            const bool open = t.isDir(k) && t.fileCount(k) > 0 && j.depth + 1 < o.maxDepth && r.w > 3 * o.minSide && r.h > 3 * o.minSide;
            out.push_back({{ti, k}, r, uint8_t(j.depth + 1), open, false});
            if (open) queue.push_back({k, r, uint8_t(j.depth + 1)});
        }
    }
}

const TreemapCell* hitTest(const std::vector<TreemapCell>& cells, float x, float y) {
    const TreemapCell* best = nullptr;
    for (const auto& c : cells)
        if (c.rect.contains(x, y) && (!best || c.depth >= best->depth)) best = &c;
    return best;
}

}  // namespace dilim
