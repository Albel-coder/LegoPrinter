#include "ContourOrganizer.h"
#include "Skeletonizer.h"
#include "StrokeRouter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

    struct Bounds {
        double minX, maxX, minY, maxY;
    };

    Bounds computeBounds(const std::vector<Point>& pts) {
        Bounds b{ pts[0].x, pts[0].x, pts[0].y, pts[0].y };
        for (const auto& p : pts) {
            if (p.x < b.minX) {
                b.minX = p.x;
            }
            if (p.x > b.maxX) {
                b.maxX = p.x;
            }
            if (p.y < b.minY) {
                b.minY = p.y;
            }
            if (p.y > b.maxY) {
                b.maxY = p.y;
            }
        }
        return b;
    }

    double dist2(const Point& a, const Point& b) {
        const double dx = a.x - b.x;
        const double dy = a.y - b.y;
        return dx * dx + dy * dy;
    }

} // namespace

ContourOrganizer::ContourOrganizer(Config config) : config(config) {}

std::vector<size_t> ContourOrganizer::readingOrder(
    const ImageProfile& profile, bool flipY) const {
    const size_t n = profile.contours.size();

    std::unordered_map<size_t, std::vector<size_t>> children;
    for (size_t j = 0; j < n; ++j) {
        const int parent = profile.contours[j].parent;
        if (parent >= 0) {
            children[static_cast<size_t>(parent)].push_back(j);
        }
    }

    struct RowInfo { double cy, h, x; };
    std::unordered_map<size_t, RowInfo> info;
    std::vector<size_t> outers;

    const double sign = flipY ? -1.0 : 1.0;

    for (size_t i = 0; i < n; ++i) {
        if (profile.contours[i].parent >= 0) {
            continue;
        }
        const auto& pts = profile.contours[i].sourcePoints.empty()
            ? profile.contours[i].points
            : profile.contours[i].sourcePoints;
        if (pts.empty()) {
            continue;
        }
        const Bounds b = computeBounds(pts);
        info[i] = { sign * (b.minY + b.maxY) / 2.0, b.maxY - b.minY, b.minX };
        outers.push_back(i);
    }

    std::unordered_map<size_t, std::vector<size_t>> marks;
    if (!outers.empty()) {
        std::unordered_map<size_t, Bounds> box;
        std::vector<double> heights;
        for (size_t i : outers) {
            const auto& c = profile.contours[i];
            box[i] = computeBounds(c.sourcePoints.empty() ? c.points : c.sourcePoints);
            heights.push_back(info[i].h);
        }
        std::nth_element(heights.begin(), heights.begin() + heights.size() / 2, heights.end());
        const double markSize = 0.4 * heights[heights.size() / 2];

        auto isMark = [&](size_t i) {
            return std::max(box[i].maxX - box[i].minX, box[i].maxY - box[i].minY) < markSize;
        };

        std::vector<size_t> letters;
        for (size_t i : outers) {
            size_t base = n;
            if (isMark(i)) {
                const double cx = 0.5 * (box[i].minX + box[i].maxX);
                const double slack = 0.25 * (box[i].maxX - box[i].minX);
                double bestGap = std::numeric_limits<double>::infinity();
                for (size_t j : outers) {
                    if (isMark(j)) {
                        continue;
                    }
                    if (cx < box[j].minX - slack || cx > box[j].maxX + slack) {
                        continue;
                    }
                    const double gap = std::max({ 0.0,
                        box[i].minY - box[j].maxY, box[j].minY - box[i].maxY });
                    if (gap <= 0.35 * info[j].h && gap < bestGap) { 
                        bestGap = gap; base = j; 
                    }
                }
            }
            if (base < n) {
                marks[base].push_back(i);
            }
            else {
                letters.push_back(i);
            }
        }
        outers = std::move(letters);
    }

    std::sort(outers.begin(), outers.end(), [&](size_t a, size_t b) {
        return info[a].cy < info[b].cy;
    });

    std::vector<std::vector<size_t>> rows;
    for (size_t i : outers) {
        bool placed = false;
        for (auto& row : rows) {
            const auto& ri = info[row[0]];
            const bool sameLine = std::abs(ri.cy - info[i].cy) < 0.6 * std::max(info[i].h, ri.h);
            // Commas sit low: we compare them not only against the first element
            // of the string, but also check for vertical overlap with any letter.
            const bool overlaps = std::any_of(row.begin(), row.end(), [&](size_t j) {
                const double overlap = 0.5 * (info[j].h + info[i].h)
                    - std::abs(info[j].cy - info[i].cy);
                return overlap > 0.25 * std::min(info[i].h, info[j].h);
            });
            if (sameLine || overlaps) {
                row.push_back(i);
                placed = true;
                break;
            }
        }
        if (!placed) {
            rows.push_back({ i });
        }
    }

    std::vector<size_t> order;
    for (auto& row : rows) {
        std::sort(row.begin(), row.end(), [&](size_t a, size_t b) {
            return info[a].x < info[b].x;
        });
        for (size_t i : row) {
            std::vector<size_t> group{ i };
            auto own = marks.find(i);
            if (own != marks.end()) {
                std::sort(own->second.begin(), own->second.end(), [&](size_t a, size_t b) {
                    return info[a].x < info[b].x;
                });
                group.insert(group.end(), own->second.begin(), own->second.end());
            }

            for (size_t g : group) {
                order.push_back(g);

                auto it = children.find(g);
                if (it == children.end()) {
                    continue;
                }

                auto kids = it->second;
                std::sort(kids.begin(), kids.end(), [&](size_t a, size_t b) {
                    return profile.contours[a].area > profile.contours[b].area;
                });
                order.insert(order.end(), kids.begin(), kids.end());
            }
        }
    }

    return order;
}

// Color classification: 3 stages
ContourOrganizer::Mode ContourOrganizer::modeFor(const Color& c) const {
    auto d2 = [](const Color& a, const Color& b) -> int {
        const int dr = int(a.r) - int(b.r);
        const int dg = int(a.g) - int(b.g);
        const int db = int(a.b) - int(b.b);
        return dr * dr + dg * dg + db * db;
    };

    const int dPerim = d2(c, config.colorPerimeter);
    const int dSkel = d2(c, config.colorSkeleton);
    const int dFill = d2(c, config.colorFill);

    // Precise hit on the anchor, within the tolerance range.
    const int tol2 = config.colorTolerance * config.colorTolerance;
    if (dSkel <= tol2 && dSkel <= dPerim && dSkel <= dFill) {
        return Mode::Skeleton;
    }
    if (dFill <= tol2 && dFill <= dPerim && dFill <= dSkel) {
        return Mode::Fill;
    }
    if (dPerim <= tol2 && dPerim <= dSkel && dPerim <= dFill) {
        return Mode::Perimeter;
    }

    // Classification by tone — robust against anti-aliasing and JPEG noise.
    const int maxC = std::max({ (int)c.r, (int)c.g, (int)c.b });
    const int minC = std::min({ (int)c.r, (int)c.g, (int)c.b });
    const int chroma = maxC - minC;

    if (chroma < config.colorMinChroma) {
        // Gray / black.
        return Mode::Perimeter;
    }

    if (c.r == maxC && c.r >= c.g && c.r >= c.b) {
        // Red dominates > skeleton.
        return Mode::Skeleton;
    }
    if (c.b == maxC && c.b >= c.r && c.b >= c.g) {
        // Blue dominates > fill.
        return Mode::Fill;
    }

    // Резерв: ближайший якорь.
    if (dSkel <= dPerim && dSkel <= dFill) {
        return Mode::Skeleton;
    }
    if (dFill <= dPerim && dFill <= dSkel) {
        return Mode::Fill;
    }
    return Mode::Perimeter;
}

void ContourOrganizer::emitClosed(ImageProfile& result,
    const std::vector<Point>& ring,
    Point& pos) const {
    if (ring.empty()) {
        return;
    }

    size_t best = 0;
    double bestD = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < ring.size(); ++i) {
        const double d = dist2(ring[i], pos);
        if (d < bestD) { 
            bestD = d; 
            best = i; 
        }
    }

    Contour stroke;
    stroke.closed = true;
    stroke.points.reserve(ring.size() + 1);
    for (size_t i = 0; i < ring.size(); ++i) {
        stroke.points.push_back(ring[(best + i) % ring.size()]);
    }
    stroke.points.push_back(stroke.points.front());

    pos = stroke.points.back();
    result.contours.push_back(std::move(stroke));
}

void ContourOrganizer::emitOpen(ImageProfile& result,
    std::vector<Point> pts,
    Point& pos) const {
    if (pts.size() < 2) {
        return;
    }

    if (dist2(pts.back(), pos) < dist2(pts.front(), pos)) {
        std::reverse(pts.begin(), pts.end());
    }

    Contour stroke;
    stroke.closed = false;
    stroke.points = std::move(pts);

    pos = stroke.points.back();
    result.contours.push_back(std::move(stroke));
}

//  Skeleton: graph -> pen path. The direction and order of the strokes are
//  determined by StrokeRouter, so they are not reversed here (no emitOpen).
void ContourOrganizer::emitSkeleton(ImageProfile& result,
    const std::vector<std::vector<Point>>& rings,
    bool flipY,
    Point& pos) const {

    SkeletonConfig skeleton;
    skeleton.resolutionMm = config.skelResolutionMm;
    skeleton.simplifyMm = config.skelSimplifyMm;
    skeleton.maxRasterSide = config.skelMaxRasterSide;
    skeleton.spurRatio = config.skelSpurRatio;
    skeleton.junctionMergeRatio = config.skelJunctionMergeRatio;

    RouterConfig router;
    router.maxRetraceMm = config.skelMaxRetraceMm;
    router.flipY = flipY;

    for (auto& s : routeStrokes(buildSkeletonGraph(rings, skeleton), router)) {
        Contour stroke;
        stroke.closed = s.closed;
        stroke.points = std::move(s.points);
        pos = stroke.points.back();
        result.contours.push_back(std::move(stroke));
    }
}

// Fill
std::vector<std::vector<Point>> ContourOrganizer::generateFillLines(
    const std::vector<std::vector<Point>>& rings,
    double stepMm) const {

    std::vector<std::vector<Point>> lines;
    if (stepMm <= 1e-6) {
        return lines;
    }

    struct Edge { double x0, y0, x1, y1; };
    std::vector<Edge> edges;
    double yMin = std::numeric_limits<double>::infinity();
    double yMax = -std::numeric_limits<double>::infinity();

    for (const auto& ring : rings) {
        if (ring.size() < 3) {
            continue;
        }
        for (size_t i = 0; i < ring.size(); ++i) {
            const Point& a = ring[i];
            const Point& b = ring[(i + 1) % ring.size()];
            yMin = std::min({ yMin, a.y, b.y });
            yMax = std::max({ yMax, a.y, b.y });
            if (std::abs(a.y - b.y) < 1e-9) {
                continue;
            }
            if (a.y < b.y) {
                edges.push_back({ a.x, a.y, b.x, b.y });
            }
            else {
                edges.push_back({ b.x, b.y, a.x, a.y });
            }
        }
    }

    if (edges.empty() || (yMax - yMin) < stepMm) {
        return lines;
    }

    for (double y = yMin + stepMm * 0.5; y < yMax; y += stepMm) {
        std::vector<double> xs;
        for (const auto& e : edges) {
            if (e.y0 <= y && y < e.y1) {
                const double t = (y - e.y0) / (e.y1 - e.y0);
                xs.push_back(e.x0 + t * (e.x1 - e.x0));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            const double x0 = xs[i];
            const double x1 = xs[i + 1];
            if (x1 - x0 < config.fillMinLineMm) {
                continue;
            }
            lines.push_back({ { x0, y }, { x1, y } });
        }
    }

    return lines;
}

// Main assembly line
ImageProfile ContourOrganizer::planStrokes(
    const ImageProfile& profile, bool flipY) const {

    ImageProfile result;
    if (profile.contours.empty()) {
        return result;
    }

    std::unordered_map<size_t, std::vector<size_t>> children;
    for (size_t j = 0; j < profile.contours.size(); ++j) {
        const int parent = profile.contours[j].parent;
        if (parent >= 0) {
            children[static_cast<size_t>(parent)].push_back(j);
        }
    }

    std::vector<size_t> remaining;
    for (size_t idx : readingOrder(profile, flipY)) {
        if (profile.contours[idx].parent < 0) {
            remaining.push_back(idx);
        }
    }

    result.contours.reserve(profile.contours.size() * 2);
    Point pos{ 0.0, 0.0 };

    while (!remaining.empty()) {
        size_t pickIdx = 0;

        if (config.order == OrderMode::Nearest) {
            double bestD = std::numeric_limits<double>::infinity();
            for (size_t k = 0; k < remaining.size(); ++k) {
                const auto& ring = profile.contours[remaining[k]].points;
                for (size_t j = 0; j < ring.size(); j += 4) {
                    const double d = dist2(ring[j], pos);
                    if (d < bestD) { 
                        bestD = d; 
                        pickIdx = k; 
                    }
                }
            }
        }

        const size_t rootIdx = remaining[pickIdx];
        remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(pickIdx));

        const Contour& root = profile.contours[rootIdx];
        if (root.points.empty()) {
            continue;
        }

        std::vector<size_t> kids;
        auto it = children.find(rootIdx);
        if (it != children.end()) kids = it->second;

        const Mode mode = modeFor(root.color);

        if (config.debugLogColor) {
            std::fprintf(stderr,
                "[ContourOrganizer] root %zu: rgb=(%d,%d,%d) mode=%s\n",
                rootIdx, root.color.r, root.color.g, root.color.b,
                mode == Mode::Skeleton ? "Skeleton" :
                mode == Mode::Fill ? "Fill" : "Perimeter");
        }

        if (mode == Mode::Perimeter) {
            emitClosed(result, root.points, pos);
            for (size_t k : kids) {
                const auto& child = profile.contours[k];
                if (!child.points.empty()) {
                    emitClosed(result, child.points, pos);
                }
            }
        }
        else if (mode == Mode::Skeleton) {
            std::vector<std::vector<Point>> rings{ root.points };
            for (size_t k : kids) {
                const auto& child = profile.contours[k];
                if (!child.points.empty()) {
                    rings.push_back(child.points);
                }
            }

            emitSkeleton(result, rings, flipY, pos);
        }
        else { // Mode::Fill
            emitClosed(result, root.points, pos);
            std::vector<std::vector<Point>> rings;
            rings.push_back(root.points);
            for (size_t k : kids) {
                const auto& child = profile.contours[k];
                if (child.points.empty()) {
                    continue;
                }
                emitClosed(result, child.points, pos);
                rings.push_back(child.points);
            }
            const auto fillLines = generateFillLines(rings, config.fillStepMm);
            for (auto& line : fillLines) {
                emitOpen(result, std::move(line), pos);
            }
        }
    }

    return result;
}
