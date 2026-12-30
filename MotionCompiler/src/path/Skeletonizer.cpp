#include "Skeletonizer.h"
#include "PathSimplifier.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

// All calculations within the file are performed in raster pixels; conversions to mm are done at the end.
namespace {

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

    // A point at a distance s along the arc from the start of the polyline.
    Point pointAt(const std::vector<Point>& p, double s) {
        for (size_t i = 1; i < p.size(); ++i) {
            const double l = dist(p[i - 1], p[i]);
            if (s <= l && l > 0.0) {
                const double t = s / l;
                return { p[i - 1].x + t * (p[i].x - p[i - 1].x),
                         p[i - 1].y + t * (p[i].y - p[i - 1].y) };
            }
            s -= l;
        }
        return p.back();
    }

    // Zhang–Suen thinning (mask 0/255)
    bool thinStep(cv::Mat& img, int step, std::vector<uchar*>& toRemove) {
        toRemove.clear();
        for (int y = 1; y < img.rows - 1; ++y) {
            const uchar* up = img.ptr<uchar>(y - 1);
            uchar* mid = img.ptr<uchar>(y);
            const uchar* dn = img.ptr<uchar>(y + 1);

            for (int x = 1; x < img.cols - 1; ++x) {
                if (!mid[x]) {
                    continue;
                }

                const int p[8] = {
                    up[x] != 0, up[x + 1] != 0, mid[x + 1] != 0, dn[x + 1] != 0,
                    dn[x] != 0, dn[x - 1] != 0, mid[x - 1] != 0, up[x - 1] != 0 };

                int count = 0, transitions = 0;
                for (int i = 0; i < 8; ++i) {
                    count += p[i];
                    transitions += (!p[i] && p[(i + 1) % 8]);
                }
                if (count < 2 || count > 6 || transitions != 1) {
                    continue;
                }

                const int c1 = step == 0 ? p[0] * p[2] * p[4] : p[0] * p[2] * p[6];
                const int c2 = step == 0 ? p[2] * p[4] * p[6] : p[0] * p[4] * p[6];
                if (!c1 && !c2) {
                    toRemove.push_back(mid + x);
                }
            }
        }

        for (uchar* px : toRemove) {
            *px = 0;
        }
        return !toRemove.empty();
    }

    void thin(cv::Mat& binary) {
        std::vector<uchar*> buffer;
        const int maxIter = std::max(binary.rows, binary.cols);
        for (int i = 0; i < maxIter; ++i) {

            const bool first = thinStep(binary, 0, buffer);
            const bool second = thinStep(binary, 1, buffer);
            if (!first && !second) {
                break;
            }
        }
    }

    struct Node {
        Point pos;
        double radius = 0.0;   // distance to the edge of the letter within the node
        bool alive = true;
    };

    struct Graph {
        std::vector<Node> nodes;
        std::vector<SkeletonEdge> edges;

        std::vector<int> degrees() const {
            std::vector<int> d(nodes.size(), 0);

            for (const auto& e : edges) { 
                ++d[e.a]; ++d[e.b]; 
            }
            return d;
        }
    };

    // Pixel skeleton -> graph. Adjacent intersecting pixels = a single node.
    Graph traceGraph(const cv::Mat& skel, const cv::Mat& dt) {
        const int W = skel.cols; const int H = skel.rows;

        auto on = [&](int x, int y) {
            return x >= 0 && x < W && y >= 0 && y < H && skel.at<uchar>(y, x) != 0;
        };

        // 8-connectivity without extra diagonals on the steps.
        std::vector<std::vector<int>> adj(static_cast<size_t>(W) * H);
        std::vector<int> pixels;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                if (!on(x, y)) {
                    continue;
                }

                const int id = y * W + x;
                pixels.push_back(id);
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if ((!dx && !dy) || !on(x + dx, y + dy)) {
                            continue;
                        }
                        if (dx && dy && (on(x + dx, y) || on(x, y + dy))) {
                            continue;
                        }
                        adj[id].push_back((y + dy) * W + x + dx);
                    }
                }
            }
        }

        auto pointOf = [&](int id) {
            return Point{ static_cast<double>(id % W), static_cast<double>(id / W) };
        };
        auto radiusOf = [&](int id) {
            return static_cast<double>(dt.at<float>(id / W, id % W));
        };

        Graph g;
        std::vector<int> nodeOf(static_cast<size_t>(W) * H, -1);
        std::vector<std::vector<int>> clusters;

        for (int id : pixels) {
            if (adj[id].size() == 2 || nodeOf[id] >= 0) {
                continue;
            }

            const int n = static_cast<int>(g.nodes.size());
            std::vector<int> cluster{ id };
            nodeOf[id] = n;
            if (adj[id].size() >= 3) {
                for (size_t k = 0; k < cluster.size(); ++k) {
                    for (int q : adj[cluster[k]]) {
                        if (adj[q].size() >= 3 && nodeOf[q] < 0) {
                            nodeOf[q] = n;
                            cluster.push_back(q);
                        }
                    }
                }
            }
            Node node;
            for (int q : cluster) {
                node.pos.x += pointOf(q).x / cluster.size();
                node.pos.y += pointOf(q).y / cluster.size();
                node.radius = std::max(node.radius, radiusOf(q));
            }
            g.nodes.push_back(node);
            clusters.push_back(std::move(cluster));
        }

        std::vector<char> visited(static_cast<size_t>(W) * H, 0);

        auto walk = [&](int from, int first, int startNode) {
            SkeletonEdge e;
            e.a = startNode;
            e.points.push_back(g.nodes[startNode].pos);
            int prev = from, cur = first;

            while (nodeOf[cur] < 0) {
                visited[cur] = 1;
                e.points.push_back(pointOf(cur));
                const int next = adj[cur][0] == prev ? adj[cur][1] : adj[cur][0];
                prev = cur;
                cur = next;
            }
            e.b = nodeOf[cur];
            e.points.push_back(g.nodes[e.b].pos);
            g.edges.push_back(std::move(e));
        };

        for (int n = 0; n < static_cast<int>(clusters.size()); ++n) {
            for (int p : clusters[n]) {
                for (int q : adj[p]) {

                    if (nodeOf[q] == n) {
                        continue;
                    }
                    if (nodeOf[q] >= 0) {
                        if (n < nodeOf[q]) {
                            g.edges.push_back({ n, nodeOf[q],
                                { 
                                    g.nodes[n].pos, g.nodes[nodeOf[q]].pos } 
                                });
                        }
                    }
                    else if (!visited[q]) {
                        walk(p, q, n);
                    }
                }
            }
        }

        // Clean rings without knots (o, 0).
        for (int id : pixels) {
            if (visited[id] || nodeOf[id] >= 0) {
                continue;
            }
            const int n = static_cast<int>(g.nodes.size());
            g.nodes.push_back({ pointOf(id), radiusOf(id), true });
            nodeOf[id] = n;
            walk(id, adj[id][0], n);
        }

        return g;
    }

    // Moves the end of the edge to center, discarding the curved segment that lies within radius.
    void snapEnd(std::vector<Point>& p, bool front, const Point& center, double radius) {
        if (p.size() < 2) {
            return;
        }
        if (!front) {
            std::reverse(p.begin(), p.end());
        }
        size_t i = 1;
        while (i + 1 < p.size() && dist(p[i], center) <= radius) {
            ++i;
        }
        std::vector<Point> out{ center };
        out.insert(out.end(), p.begin() + static_cast<std::ptrdiff_t>(i), p.end());
        p = std::move(out);
        if (!front) {
            std::reverse(p.begin(), p.end());
        }
    }

    bool removeTinyLoops(Graph& g, double R) {
        const size_t before = g.edges.size();
        g.edges.erase(std::remove_if(g.edges.begin(), g.edges.end(),
            [&](const SkeletonEdge& e) {
                // A real ring around a hole is no shorter than 2*pi*R.
                return e.a == e.b && pathLength(e.points) < 4.0 * R;
            }), g.edges.end());

        return g.edges.size() != before;
    }

    // Sharp vertex (w, M, v): the skeleton yields a Y shape with a wedge extending into the corner.
    // Instead of cutting off the wedge, we shift the vertex itself into it — the corner remains sharp.
    bool sharpenCorner(Graph& g, double R) {
        const auto deg = g.degrees();
        for (size_t i = 0; i < g.edges.size(); ++i) {
            int tip = -1, j = -1;
            if (deg[g.edges[i].a] == 1 && deg[g.edges[i].b] == 3) {
                tip = g.edges[i].a; j = g.edges[i].b; 
            }
            else if (deg[g.edges[i].b] == 1 && deg[g.edges[i].a] == 3) { 
                tip = g.edges[i].b; j = g.edges[i].a; 
            }
            else {
                continue;
            }

            const double len = pathLength(g.edges[i].points);
            if (len > 2.5 * R) {
                continue;
            }

            const Point c = g.nodes[j].pos;
            auto heading = [&](const std::vector<Point>& p) {   // p starts at node j
                const Point q = pointAt(p, std::min(pathLength(p), 4.0 * R));
                const double l = std::max(1e-9, dist(c, q));
                return Point{ (q.x - c.x) / l, (q.y - c.y) / l };
            };

            std::vector<Point> arms;
            for (size_t k = 0; k < g.edges.size(); ++k) {
                const auto& e = g.edges[k];

                if (k == i || (e.a == j && e.b == j)) {
                    continue;
                }
                if (e.a == j) {
                    arms.push_back(heading(e.points));
                }
                if (e.b == j) {
                    arms.push_back(heading({ e.points.rbegin(), e.points.rend() }));
                }
            }
            if (arms.size() != 2) {
                continue;
            }

            const Point t = g.nodes[tip].pos;
            const double l = std::max(1e-9, dist(c, t));
            const Point out{ (t.x - c.x) / l, (t.y - c.y) / l };
            auto cosOf = [](const Point& u, const Point& v) { 
                return u.x * v.x + u.y * v.y; 
            };

            // Both branches point away from the wedge and form an acute angle.
            if (cosOf(out, arms[0]) > -0.5 || cosOf(out, arms[1]) > -0.5) {
                continue;
            }
            if (cosOf(arms[0], arms[1]) < -0.2) {
                continue;
            }

            g.edges.erase(g.edges.begin() + static_cast<std::ptrdiff_t>(i));
            for (auto& e : g.edges) {
                if (e.a == j) {
                    snapEnd(e.points, true, t, len + R);
                }
                if (e.b == j) {
                    snapEnd(e.points, false, t, len + R);
                }
            }
            g.nodes[j].pos = t;
            g.nodes[tip].alive = false;
            return true;
        }
        return false;
    }

    // Removes whiskers at one intersection per call (starting with the smallest ones).
    bool pruneSpurs(Graph& g, double spurRatio, double R) {
        const auto deg = g.degrees();

        struct Spur { size_t edge; int junction; int tip; double protrusion, length; };
        std::vector<Spur> spurs;

        for (size_t i = 0; i < g.edges.size(); ++i) {
            const auto& e = g.edges[i];
            int j = -1, t = -1;
            if (deg[e.a] == 1 && deg[e.b] >= 3) { 
                t = e.a; j = e.b; 
            }
            else if (deg[e.b] == 1 && deg[e.a] >= 3) { 
                t = e.b; j = e.a; 
            }
            else {
                continue;
            }

            const double len = pathLength(e.points);
            const double rj = g.nodes[j].radius;
            const double rt = g.nodes[t].radius;
            const double protrusion = len + rt - rj;

            // A short projection or wedge that tapers into an acute angle within the letter.
            const bool corner = rt < 0.5 * R && len < 2.5 * R * spurRatio;
            if (protrusion < spurRatio* R || corner) {
                spurs.push_back({ i, j, t, protrusion, len });
            }
        }
        if (spurs.empty()) {
            return false;
        }

        const int junction = std::min_element(spurs.begin(), spurs.end(),
            [](const Spur& a, const Spur& b) { 
                return a.protrusion < b.protrusion; 
            })->junction;

        std::vector<Spur> here;
        for (const auto& s : spurs) {
            if (s.junction == junction) {
                here.push_back(s);
            }
        }

        // A star made entirely of projections: keep the longest one.
        std::sort(here.begin(), here.end(),
            [](const Spur& a, const Spur& b) { 
                return a.length > b.length; 
            });
        if (static_cast<int>(here.size()) == deg[junction]) {
            here.erase(here.begin());
        }

        std::sort(here.begin(), here.end(),
            [](const Spur& a, const Spur& b) { 
                return a.edge > b.edge; 
            });
        for (const auto& s : here) {
            g.nodes[s.tip].alive = false;
            g.edges.erase(g.edges.begin() + static_cast<std::ptrdiff_t>(s.edge));
        }
        return !here.empty();
    }

    // A node of degree 2 is not a true node: we merge the two incident edges.
    bool mergeChain(Graph& g) {
        const auto deg = g.degrees();
        for (int n = 0; n < static_cast<int>(g.nodes.size()); ++n) {
            if (!g.nodes[n].alive || deg[n] != 2) {
                continue;
            }

            std::vector<size_t> inc;
            for (size_t i = 0; i < g.edges.size(); ++i) {
                if (g.edges[i].a == n || g.edges[i].b == n) {
                    inc.push_back(i);
                }
            }
            if (inc.size() != 2) {
                continue;   // this is a loop
            }

            SkeletonEdge first = g.edges[inc[0]];
            SkeletonEdge second = g.edges[inc[1]];
            if (first.b != n) { 
                std::swap(first.a, first.b); 
                std::reverse(first.points.begin(), first.points.end()); 
            }
            if (second.a != n) { 
                std::swap(second.a, second.b); 
                std::reverse(second.points.begin(), second.points.end());
            }

            first.b = second.b;
            first.points.insert(first.points.end(), second.points.begin() + 1, second.points.end());

            g.edges[inc[0]] = std::move(first);
            g.edges.erase(g.edges.begin() + static_cast<std::ptrdiff_t>(inc[1]));
            g.nodes[n].alive = false;
            return true;
        }
        return false;
    }

    // An X intersection, after thinning, looks like two T s side by side — we merge them.
    bool contractShortEdge(Graph& g, double ratio) {
        const auto deg = g.degrees();

        int best = -1;
        double bestLen = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < g.edges.size(); ++i) {
            const auto& e = g.edges[i];
            if (e.a == e.b || deg[e.a] < 3 || deg[e.b] < 3) {
                continue;
            }

            const double len = pathLength(e.points);
            if (len < ratio * (g.nodes[e.a].radius + g.nodes[e.b].radius) && len < bestLen) {
                best = static_cast<int>(i);
                bestLen = len;
            }
        }
        if (best < 0) {
            return false;
        }

        const int a = g.edges[best].a;
        const int b = g.edges[best].b;
        const Point mid = pointAt(g.edges[best].points, bestLen / 2.0);
        const double radius = std::max(g.nodes[a].radius, g.nodes[b].radius);
        g.edges.erase(g.edges.begin() + best);

        for (auto& e : g.edges) {
            if (e.a == a || e.a == b) { 
                e.a = a; 
                snapEnd(e.points, true, mid, radius); 
            }
            if (e.b == a || e.b == b) { 
                e.b = a; 
                snapEnd(e.points, false, mid, radius); 
            }
        }
        g.nodes[a].pos = mid;
        g.nodes[a].radius = radius;
        g.nodes[b].alive = false;
        return true;
    }

    // Places an intersection at the point where the tangents of the incoming lines meet,
    // and straightens the approaches to it: the lines pass through one another without any kinks.
    void straightenJunctions(Graph& g) {
        const auto deg = g.degrees();
        for (int n = 0; n < static_cast<int>(g.nodes.size()); ++n) {
            if (!g.nodes[n].alive || deg[n] < 3) {
                continue;
            }

            const Point p0 = g.nodes[n].pos;
            const double r = std::max(1.0, g.nodes[n].radius);

            const double lambda = 0.15;   // attraction toward the initial position
            double m11 = lambda, m12 = 0.0, m22 = lambda;
            double v1 = lambda * p0.x, v2 = lambda * p0.y;

            auto addLine = [&](const std::vector<Point>& p) {
                const double len = pathLength(p);
                if (len < r) {
                    return;
                }
                const Point s = pointAt(p, std::min(1.5 * r, 0.4 * len));
                const Point t = pointAt(p, std::min(len, 3.5 * r));
                const double l = dist(s, t);
                if (l < 1.0) {
                    return;
                }
                const double dx = (t.x - s.x) / l, dy = (t.y - s.y) / l;
                const double a = 1.0 - dx * dx, b = -dx * dy, c = 1.0 - dy * dy;
                m11 += a; m12 += b; m22 += c;
                v1 += a * s.x + b * s.y;
                v2 += b * s.x + c * s.y;
            };

            for (const auto& e : g.edges) {
                if (e.a == n) {
                    addLine(e.points);
                }
                if (e.b == n) {
                    addLine({ e.points.rbegin(), e.points.rend() });
                }
            }

            const double det = m11 * m22 - m12 * m12;
            const Point x{ (v1 * m22 - v2 * m12) / det, (m11 * v2 - m12 * v1) / det };
            if (dist(x, p0) < 1.5 * r) {
                g.nodes[n].pos = x;
            }

            for (auto& e : g.edges) {
                if (e.a == n) {
                    snapEnd(e.points, true, g.nodes[n].pos, std::min(1.5 * r, 0.6 * pathLength(e.points)));
                }
                if (e.b == n) {
                    snapEnd(e.points, false, g.nodes[n].pos, std::min(1.5 * r, 0.6 * pathLength(e.points)));
                }
            }
        }
    }

    // The skeleton is shorter than the letter by approximately half the letter's thickness: extend the free ends.
    void extendEnds(Graph& g, const cv::Mat& dt, double R) {
        const auto deg = g.degrees();
        for (auto& e : g.edges) {
            for (int side = 0; side < 2; ++side) {
                const int n = side == 0 ? e.a : e.b;
                if (deg[n] != 1) {
                    continue;
                }

                if (side == 0) {
                    std::reverse(e.points.begin(), e.points.end());
                }
                const std::vector<Point> rev(e.points.rbegin(), e.points.rend());
                const double len = pathLength(rev);

                // The final segment of the skeleton at the end of the curve (the "hook"):
                // remove it and continue the line along the tangent.
                const double trim = std::min(R, 0.3 * len);
                const Point cut = pointAt(rev, trim);
                const Point back = pointAt(rev, std::min(len, trim + 2.0 * R));
                const double l = dist(back, cut);

                if (l > 1.0) {
                    double walked = 0.0;
                    while (e.points.size() > 1) {
                        const double seg = dist(e.points[e.points.size() - 2], e.points.back());
                        if (walked + seg > trim) {
                            break;
                        }

                        walked += seg;
                        e.points.pop_back();
                    }
                    e.points.back() = cut;

                    Point last = cut;
                    for (double s = 0.5; s <= trim + 1.5 * R; s += 0.5) {
                        const Point q{ cut.x + (cut.x - back.x) / l * s,
                                       cut.y + (cut.y - back.y) / l * s };
                        const int x = static_cast<int>(std::lround(q.x));
                        const int y = static_cast<int>(std::lround(q.y));
                        if (x < 0 || y < 0 || x >= dt.cols || y >= dt.rows) {
                            break;
                        }
                        if (dt.at<float>(y, x) < 0.5 * R) {
                            break;
                        }
                        last = q;
                    }
                    if (dist(last, cut) > 0.0) {
                        e.points.push_back(last);
                    }
                    g.nodes[n].pos = last;
                }
                if (side == 0) {
                    std::reverse(e.points.begin(), e.points.end());
                }
            }
        }
    }

    // Gaussian smoothing of pixelated steps. The endpoints of an open line remain fixed.
    std::vector<Point> smooth(const std::vector<Point>& src, double sigma, bool ring) {
        const double len = pathLength(src);
        const int n = static_cast<int>(std::ceil(len));
        if (n < 4) {
            return src;
        }

        std::vector<Point> q;
        q.reserve(static_cast<size_t>(n) + 1);
        for (int i = 0; i <= n; ++i) {
            q.push_back(pointAt(src, len * i / n));
        }

        const int k = std::min(static_cast<int>(std::ceil(3.0 * sigma)), n - 1);
        auto sample = [&](int i) -> Point {
            if (ring) {
                return q[static_cast<size_t>((i % n + n) % n)];
            }
            if (i < 0) {
                return { 2 * q.front().x - q[-i].x, 2 * q.front().y - q[-i].y };
            }
            if (i > n) return { 2 * q.back().x - q[2 * n - i].x, 2 * q.back().y - q[2 * n - i].y };
            return q[i];
        };

        std::vector<Point> out(q.size());
        for (int i = 0; i <= n; ++i) {
            double sx = 0.0, sy = 0.0, sw = 0.0;

            for (int j = -k; j <= k; ++j) {
                const double w = std::exp(-0.5 * j * j / (sigma * sigma));
                const Point p = sample(i + j);
                sx += w * p.x; sy += w * p.y; sw += w;
            }
            out[i] = { sx / sw, sy / sw };
        }

        return out;
    }

} // namespace

SkeletonGraph buildSkeletonGraph(const std::vector<std::vector<Point>>& rings,
    const SkeletonConfig& config) {
    SkeletonGraph result;
    if (rings.empty() || rings[0].size() < 3) {
        return result;
    }

    // --- Dimensions and half-thickness estimate (area / perimeter) ---
    double minX = std::numeric_limits<double>::infinity(), minY = minX;
    double maxX = -minX, maxY = -minX;
    double area = 0.0, perimeter = 0.0;
    for (size_t r = 0; r < rings.size(); ++r) {
        const auto& ring = rings[r];
        double a = 0.0;
        for (size_t i = 0; i < ring.size(); ++i) {
            const Point& p = ring[i];
            const Point& q = ring[(i + 1) % ring.size()];
            a += p.x * q.y - q.x * p.y;
            perimeter += dist(p, q);
            minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
        }
        area += (r == 0 ? 0.5 : -0.5) * std::abs(a);
    }
    const double span = std::max(maxX - minX, maxY - minY);
    if (span <= 0.0 || perimeter <= 0.0) {
        return result;
    }

    // --- Rasterization ---
    double res = config.resolutionMm;
    if (res <= 0.0) res = std::max(0.02, std::abs(area) / perimeter / 10.0);
    res = std::max(res, span / std::max(16, config.maxRasterSide - 8));

    const int pad = 3;
    const int W = static_cast<int>(std::ceil((maxX - minX) / res)) + 2 * pad + 1;
    const int H = static_cast<int>(std::ceil((maxY - minY) / res)) + 2 * pad + 1;

    const int shift = 4;   // subpixel precision for fillPoly
    std::vector<std::vector<cv::Point>> polys;
    for (const auto& ring : rings) {
        if (ring.size() < 3) {
            continue;
        }
        std::vector<cv::Point> poly;
        poly.reserve(ring.size());
        for (const auto& p : ring) {
            poly.emplace_back(
                static_cast<int>(std::lround(((p.x - minX) / res + pad) * (1 << shift))),
                static_cast<int>(std::lround(((p.y - minY) / res + pad) * (1 << shift))));
        }
        polys.push_back(std::move(poly));
    }

    cv::Mat mask = cv::Mat::zeros(H, W, CV_8U);
    cv::fillPoly(mask, polys, cv::Scalar(255), cv::LINE_8, shift);
    if (cv::countNonZero(mask) == 0) {
        return result;
    }

    cv::Mat dt;
    cv::distanceTransform(mask, dt, cv::DIST_L2, 5);
    thin(mask);

    // --- Typical half-thickness: the median of the distances to the edge, measured along the skeleton ---
    std::vector<float> radii;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            if (mask.at<uchar>(y, x)) {
                radii.push_back(dt.at<float>(y, x));
            }
        }
    }
    if (radii.empty()) {
        return result;
    }
    std::nth_element(radii.begin(), radii.begin() + radii.size() / 2, radii.end());
    const double R = std::max(1.0f, radii[radii.size() / 2]);

    // --- Graph construction and cleanup ---
    Graph g = traceGraph(mask, dt);
    while (removeTinyLoops(g, R)
        || mergeChain(g)
        || sharpenCorner(g, R)
        || pruneSpurs(g, config.spurRatio, R)
        || contractShortEdge(g, config.junctionMergeRatio)) {
    }
    straightenJunctions(g);
    extendEnds(g, dt, R);

    // --- Conversion to mm ---
    auto toMm = [&](const Point& p) {
        return Point{ minX + (p.x - pad) * res, minY + (p.y - pad) * res };
    };

    const auto deg = g.degrees();
    std::vector<int> newIndex(g.nodes.size(), -1);
    for (size_t i = 0; i < g.nodes.size(); ++i) {
        if (!g.nodes[i].alive) {
            continue;
        }

        newIndex[i] = static_cast<int>(result.nodes.size());
        result.nodes.push_back({ toMm(g.nodes[i].pos) });
    }

    const double eps = std::max(config.simplifyMm, 0.75 * res);
    for (const auto& e : g.edges) {
        const bool ring = e.a == e.b && deg[e.a] == 2;
        std::vector<Point> pts = smooth(e.points, std::max(2.0, 0.4 * R), ring);
        if (ring) {
            pts.push_back(pts.front());
        }
        for (auto& p : pts) p = toMm(p);
        pts = PathSimplifier::simplifyOpen(pts, eps);
        if (!ring) {
            pts.front() = result.nodes[newIndex[e.a]].pos;
            pts.back() = result.nodes[newIndex[e.b]].pos;
        }
        else {
            pts.back() = pts.front();
            result.nodes[newIndex[e.a]].pos = pts.front();
        }
        result.edges.push_back({ newIndex[e.a], newIndex[e.b], std::move(pts) });
    }

    result.strokeRadius = R * res;
    return result;
}
