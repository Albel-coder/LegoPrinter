#include "StrokeRouter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <utility>
#include <vector>

// Concept: A single "curve" is defined as a continuous pen stroke that passes 
// straight through intersections (tangentially). Any pair of intersecting 
// curves is drawn as two separate strokes: first one, then—after lifting 
// the pen—the other. The second curve is physically laid over the first 
// at the point of intersection; this ensures there are no visible "gaps" 
// resulting from mechanical inaccuracies.
//
// A key distinction from the classic "Eulerian path with minimal pen lifts" 
// approach is that we do NOT join curves at an intersection to form an 
// angle, nor do we re-traverse an intersection simply to reduce the 
// number of pen lifts. Each curve is drawn in its entirety exactly once.
namespace {

    const double PI = 3.14159265358979323846;
    const double INF = std::numeric_limits<double>::infinity();

    double dist(const Point& a, const Point& b) {
        return std::hypot(a.x - b.x, a.y - b.y);
    }

    double pathLength(const std::vector<Point>& p) {
        double length = 0.0;
        for (size_t i = 1; i < p.size(); ++i) {
            length += dist(p[i - 1], p[i]);
        }
        return length;
    }

    // The direction of the exit from the start of the polyline, measured over a length of 'probe'.
    Point headingOf(const std::vector<Point>& p, double probe) {
        double s = std::min(probe, pathLength(p) * 0.5);
        Point q = p.back();
        for (size_t i = 1; i < p.size(); ++i) {
            const double l = dist(p[i - 1], p[i]);

            if (s <= l && l > 0.0) {
                const double t = s / l;
                q = { p[i - 1].x + t * (p[i].x - p[i - 1].x),
                      p[i - 1].y + t * (p[i].y - p[i - 1].y) };
                break;
            }
            s -= l;
        }

        const double l = dist(p.front(), q);
        if (l < 1e-9) {
            return { 0.0, 0.0 };
        }
        return { (q.x - p.front().x) / l, (q.y - p.front().y) / l };
    }

    class Router {
    public:
        Router(const SkeletonGraph& graph, const RouterConfig& config,
            const std::vector<int>& nodes, const std::vector<int>& edges)
            : g_(graph), cfg_(config), nodes_(nodes), edges_(edges) {

            double maxX = -INF, minY = INF, maxY = -INF;
            minX_ = INF;
            for (int e : edges_) {
                for (const auto& p : g_.edges[e].points) {
                    minX_ = std::min(minX_, p.x); maxX = std::max(maxX, p.x);
                    minY = std::min(minY, p.y);   maxY = std::max(maxY, p.y);
                }
            }

            top_ = cfg_.flipY ? maxY : minY;
            size_ = std::max(maxX - minX_, maxY - minY);
        }

        std::vector<PenStroke> run() {
            prepareDarts();
            pairDarts();
            auto trails = traceTrails();
            orientTrails(trails);
            sortTrails(trails);
            return emitTrails(trails);
        }

    private:
        // Orientation and order

        // The smaller the value, the further 
        // to the top-left it is—that is, more convenient for starting a stroke.
        double readingCost(const Point& point) const {
            const double down = cfg_.flipY ? top_ - point.y : point.y - top_;
            return (point.x - minX_) + down;
        }

        // How unnatural it is to begin a stroke at this junction: a person
        // starts from the top left and from the end of a line, rather than from an intersection.
        double startPenalty(int node) const {
            return 1.5 * readingCost(g_.nodes[node].pos)
                + (degree_[node] == 1 ? 0.0 : 0.5 * size_);
        }

        // Constructing arcs

        void prepareDarts() {
            degree_.assign(g_.nodes.size(), 0);
            for (int e : edges_) {
                ++degree_[g_.edges[e].a];
                ++degree_[g_.edges[e].b];
            }

            at_.assign(g_.nodes.size(), {});
            heading_.assign(edges_.size() * 2, { 0.0, 0.0 });

            const double probe = 3.0 * g_.strokeRadius;
            for (size_t i = 0; i < edges_.size(); ++i) {
                const SkeletonEdge& edge = g_.edges[edges_[i]];
                at_[edge.a].push_back(static_cast<int>(2 * i));
                at_[edge.b].push_back(static_cast<int>(2 * i + 1));
                heading_[2 * i] = headingOf(edge.points, probe);
                heading_[2 * i + 1] = headingOf(
                    { edge.points.rbegin(), edge.points.rend() }, probe);
            }
            partner_.assign(edges_.size() * 2, -1);
        }

        // Rotation angle of the pen when transitioning from a to b: 0 = straight, PI = U-turn.
        double turn(int a, int b) const {
            const double dot = -(heading_[a].x * heading_[b].x
                + heading_[a].y * heading_[b].y);
            return std::acos(std::clamp(dot, -1.0, 1.0));
        }

        // Optimal pairing of arcs at a node (minimizing the total turning angle).
        // If there is an odd number of arcs, one arc remains unpaired—this marks the end
        // of a branching curve that will be drawn as a separate stroke.
        double matchDarts(std::vector<int> darts,
            std::vector<std::pair<int, int>>& out) const {
            out.clear();
            if (darts.size() < 2) {
                return 0.0;
            }

            const int a = darts.front();
            darts.erase(darts.begin());

            double best = INF;
            std::vector<std::pair<int, int>> sub;
            for (size_t i = 0; i < darts.size(); ++i) {
                std::vector<int> rest = darts;
                rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(i));
                const double c = turn(a, darts[i]) + matchDarts(rest, sub);
                if (c < best) { 
                    best = c; 
                    out = sub; 
                    out.push_back({ a, darts[i] }); 
                }
            }

            if (darts.size() % 2 == 0) {
                const double c = matchDarts(darts, sub);
                if (c < best) { 
                    best = c; 
                    out = sub; 
                }
            }
            return best;
        }

        void pairDarts() {
            for (int n : nodes_) {
                std::vector<int> darts = at_[n];
                std::vector<std::pair<int, int>> pairs;
                if (darts.size() <= 10) {
                    matchDarts(darts, pairs);
                }
                else {
                    // A very complex node — handled greedily, based on the minimum angle.
                    while (darts.size() > 1) {
                        size_t bi = 0, bj = 1;
                        for (size_t i = 0; i < darts.size(); ++i)
                            for (size_t j = i + 1; j < darts.size(); ++j)
                                if (turn(darts[i], darts[j]) < turn(darts[bi], darts[bj])) {
                                    bi = i; bj = j;
                                }

                        pairs.push_back({ darts[bi], darts[bj] });
                        darts.erase(darts.begin() + static_cast<std::ptrdiff_t>(bj));
                        darts.erase(darts.begin() + static_cast<std::ptrdiff_t>(bi));
                    }
                }
                for (const auto& p : pairs) {
                    partner_[p.first] = p.second;
                    partner_[p.second] = p.first;
                }
            }
        }

        // Decomposition into paths based on the current pairs. Open paths
        // begin with unpaired edges; then, the remaining cycles are collected.
        std::vector<std::vector<int>> traceTrails() const {
            std::vector<std::vector<int>> trails;
            std::vector<char> used(edges_.size(), 0);

            auto follow = [&](int d) {
                std::vector<int> seq;

                while (d >= 0 && !used[d / 2]) {
                    used[d / 2] = 1;
                    seq.push_back(d);
                    d = partner_[d ^ 1];
                }
                if (!seq.empty()) {
                    trails.push_back(std::move(seq));
                }
            };

            for (size_t d = 0; d < partner_.size(); ++d) {
                if (partner_[d] < 0) {
                    follow(static_cast<int>(d));
                }
            }
            for (size_t d = 0; d < partner_.size(); ++d) {
                follow(static_cast<int>(d));
            }
            return trails;
        }

        // Orientation of open paths: start from the more natural
        // end. Closed loops are oriented within emitTrails (which is also
        // where the starting point is selected).
        void orientTrails(std::vector<std::vector<int>>& trails) const {
            for (auto& seq : trails) {
                if (partner_[seq.front()] >= 0) {
                    continue;
                }

                const int from = dartStartPos(seq.front());
                const int to = dartEndPos(seq.back());
                if (startPenalty(to) < startPenalty(from)) {
                    std::reverse(seq.begin(), seq.end());
                    for (int& d : seq) {
                        d ^= 1;
                    }
                }
            }
        }

        // Sorting key: the readability of the point where drawing begins.
        // For a ring, this is the minimum value across all its nodes 
        // (orientRing will make the selection from there).
        double trailStartCost(const std::vector<int>& seq) const {
            if (partner_[seq.front()] < 0) {
                return readingCost(g_.nodes[dartStartPos(seq.front())].pos);
            }
            double best = INF;
            for (int d : seq) {
                best = std::min(best, readingCost(g_.nodes[dartStartPos(d)].pos));
            }
            return best;
        }

        void sortTrails(std::vector<std::vector<int>>& trails) const {
            std::stable_sort(trails.begin(), trails.end(),
                [&](const auto& a, const auto& b) {
                    return trailStartCost(a) < trailStartCost(b);
                });
        }

        int dartStartPos(int d) const {
            const SkeletonEdge& edge = g_.edges[edges_[d / 2]];
            return (d & 1) ? edge.b : edge.a;
        }

        int dartEndPos(int d) const {
            const SkeletonEdge& edge = g_.edges[edges_[d / 2]];
            return (d & 1) ? edge.a : edge.b;
        }

        std::vector<Point> pointsOf(int dart) const {
            auto p = g_.edges[edges_[dart / 2]].points;
            if (dart & 1) {
                std::reverse(p.begin(), p.end());
            }
            return p;
        }

        std::vector<PenStroke> emitTrails(std::vector<std::vector<int>>& trails) const {
            std::vector<PenStroke> result;
            result.reserve(trails.size());

            for (auto& seq : trails) {
                const bool cycle = partner_[seq.front()] >= 0;

                PenStroke stroke;
                for (int d : seq) {
                    const auto p = pointsOf(d);
                    stroke.points.insert(stroke.points.end(),
                        p.begin() + (stroke.points.empty() ? 0 : 1), p.end());
                }
                if (stroke.points.size() < 2) {
                    continue;
                }

                stroke.closed = dist(stroke.points.front(), stroke.points.back()) < 1e-6;

                if (cycle && stroke.closed) {
                    orientRing(stroke);
                }
                result.push_back(std::move(stroke));
            }
            return result;
        }

        // For a closed loop (o), start at the top and move counterclockwise.
        void orientRing(PenStroke& s) const {
            auto& p = s.points;
            if (p.size() < 2) {
                return;
            }
            p.pop_back();

            double area = 0.0;
            for (size_t i = 0; i < p.size(); ++i) {
                const Point& a = p[i];
                const Point& b = p[(i + 1) % p.size()];
                area += a.x * b.y - b.x * a.y;
            }
            if ((area > 0.0) != cfg_.flipY) {
                std::reverse(p.begin(), p.end());
            }

            auto startCost = [&](const Point& q) {
                const double down = cfg_.flipY ? top_ - q.y : q.y - top_;
                return down + 0.25 * (q.x - minX_);
            };

            const auto first = std::min_element(p.begin(), p.end(),
                [&](const Point& a, const Point& b) { 
                    return startCost(a) < startCost(b); 
            });

            std::rotate(p.begin(), first, p.end());
            p.push_back(p.front());
        }

        const SkeletonGraph& g_;
        const RouterConfig& cfg_;
        const std::vector<int>& nodes_;
        const std::vector<int>& edges_;

        double minX_ = 0.0; double top_ = 0.0; double size_ = 0.0;
        std::vector<int> degree_;
        std::vector<int> partner_;
        std::vector<Point> heading_;
        std::vector<std::vector<int>> at_;
    };

    // The dot (., dot over the i) is a small circle.
    PenStroke makeDot(const Point& c, double radius) {
        PenStroke s;
        s.closed = true;

        for (int i = 0; i <= 8; ++i) {
            const double a = 2.0 * PI * (i % 8) / 8.0;
            s.points.push_back({ c.x + radius * std::cos(a), c.y + radius * std::sin(a) });
        }
        return s;
    }

} // namespace

std::vector<PenStroke> routeStrokes(const SkeletonGraph& graph, const RouterConfig& config) {
    // Connected components (disjoint-set data structure).
    std::vector<int> root(graph.nodes.size());
    std::iota(root.begin(), root.end(), 0);
    auto find = [&](int x) {
        while (root[x] != x) {
            x = root[x] = root[root[x]];
        }
        return x;
    };
    for (const auto& e : graph.edges) {
        root[find(e.a)] = find(e.b);
    }

    struct Component { std::vector<int> nodes, edges; double length = 0.0; };
    std::unordered_map<int, size_t> index;
    std::vector<Component> components;
    for (int n = 0; n < static_cast<int>(graph.nodes.size()); ++n) {
        const auto it = index.emplace(find(n), components.size());
        if (it.second) {
            components.emplace_back();
        }
        components[it.first->second].nodes.push_back(n);
    }
    for (int e = 0; e < static_cast<int>(graph.edges.size()); ++e) {
        Component& c = components[index[find(graph.edges[e].a)]];
        c.edges.push_back(e);
        c.length += pathLength(graph.edges[e].points);
    }

    // First the large parts, then the small details (much like how a person places dots).
    std::stable_sort(components.begin(), components.end(),
        [](const Component& a, const Component& b) 
        { 
            return a.length > b.length; 
        });

    std::vector<PenStroke> result;
    for (const auto& c : components) {
        if (c.length < graph.strokeRadius) {
            result.push_back(makeDot(graph.nodes[c.nodes.front()].pos,
                0.5 * graph.strokeRadius));
            continue;
        }
        auto strokes = Router(graph, config, c.nodes, c.edges).run();
        for (auto& s : strokes) {
            result.push_back(std::move(s));
        }
    }

    return result;
}
