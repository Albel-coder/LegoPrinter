#include "StrokeRouter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <utility>
#include <vector>

// Идея: каждая связная часть буквы рисуется одним маршрутом (эйлеров путь).
//  1) узлы с нечётной степенью попарно соединяются повторным проходом
//     (или подъёмом пера, если повтор слишком длинный);
//  2) на каждом узле входящие линии объединяются так, чтобы перо шло
//     как можно прямее — через пересечение, а не сворачивая на нём;
//  3) получившиеся отдельные кольца вшиваются в один маршрут.
//
// «Dart» — конец ребра в узле: 2*i (начало ребра i) и 2*i+1 (его конец).
// Проход ребра задаётся dart-ом, из которого перо выходит; приходит оно в d^1.
namespace {

    const double PI = 3.14159265358979323846;
    const double INF = std::numeric_limits<double>::infinity();

    double dist(const Point& a, const Point& b) {
        return std::hypot(a.x - b.x, a.y - b.y);
    }

    double pathLength(const std::vector<Point>& p) {
        double len = 0.0;
        for (size_t i = 1; i < p.size(); ++i) len += dist(p[i - 1], p[i]);
        return len;
    }

    // Направление выхода из начала полилинии, измеренное на длине probe.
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
        if (l < 1e-9) return { 0.0, 0.0 };
        return { (q.x - p.front().x) / l, (q.y - p.front().y) / l };
    }

    struct Link {
        int edge;      // ребро графа или -1 (перелёт с поднятым пером)
        int u, v;
    };

    class Router {
    public:
        Router(const SkeletonGraph& graph, const RouterConfig& config,
            const std::vector<int>& nodes, const std::vector<int>& edges)
            : g_(graph), cfg_(config), nodes_(nodes), edges_(edges) {

            minX_ = INF; double maxX = -INF, minY = INF, maxY = -INF;
            for (int e : edges_) {
                for (const auto& p : g_.edges[e].points) {
                    minX_ = std::min(minX_, p.x); maxX = std::max(maxX, p.x);
                    minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
                }
            }
            top_ = cfg_.flipY ? maxY : minY;
            size_ = std::max(maxX - minX_, maxY - minY);
        }

        std::vector<PenStroke> run() {
            for (int e : edges_) links_.push_back({ e, g_.edges[e].a, g_.edges[e].b });
            degree_.assign(g_.nodes.size(), 0);
            for (int e : edges_) { ++degree_[g_.edges[e].a]; ++degree_[g_.edges[e].b]; }

            std::vector<int> odd;
            for (int n : nodes_) if (degree_[n] % 2) odd.push_back(n);

            int start = -1, end = -1;
            if (!odd.empty()) balance(odd, start, end);

            prepareDarts();
            pairDarts();
            mergeTrails();
            return emit();
        }

    private:
        // Чем меньше, тем «левее и выше», т.е. удобнее для начала штриха.
        double readingCost(const Point& p) const {
            const double down = cfg_.flipY ? top_ - p.y : p.y - top_;
            return (p.x - minX_) + down;
        }

        // Насколько неестественно начинать штрих в этом узле: человек
        // начинает сверху слева и с конца линии, а не с перекрёстка.
        double startPenalty(int node) const {
            return 1.5 * readingCost(g_.nodes[node].pos)
                + (degree_[node] == 1 ? 0.0 : 0.5 * size_);
        }

        // Добавляет повторные проходы / перелёты, оставляя два нечётных узла.
        void balance(const std::vector<int>& odd, int& start, int& end) {
            const int n = static_cast<int>(odd.size());
            // Абсолютный предел длины повтора (мм). Всё, что длиннее —
            // подъём пера. Это ключевой параметр качества печати.
            const double liftCost = std::max(0.0, cfg_.maxRetraceMm);

            // Кратчайшие пути по линиям буквы (Дейкстра).
            std::vector<std::vector<double>> d(n, std::vector<double>(n, INF));
            std::vector<std::vector<int>> via(n);
            for (int i = 0; i < n; ++i) {
                std::vector<double> best(g_.nodes.size(), INF);
                via[i].assign(g_.nodes.size(), -1);
                std::vector<char> done(g_.nodes.size(), 0);
                best[odd[i]] = 0.0;
                for (;;) {
                    int u = -1;
                    for (int v : nodes_) {
                        if (!done[v] && best[v] < INF && (u < 0 || best[v] < best[u])) u = v;
                    }
                    if (u < 0) break;
                    done[u] = 1;
                    for (int e : edges_) {
                        const auto& edge = g_.edges[e];
                        if (edge.a != u && edge.b != u) continue;
                        const int w = edge.a == u ? edge.b : edge.a;
                        const double nd = best[u] + pathLength(edge.points);
                        if (nd < best[w]) { best[w] = nd; via[i][w] = e; }
                    }
                }
                for (int j = 0; j < n; ++j) d[i][j] = best[odd[j]];
            }

            auto pairCost = [&](int i, int j) { return std::min(d[i][j], liftCost); };

            std::vector<std::pair<int, int>> pairs;
            int s = -1, t = -1;

            if (n <= 16) {
                // Точное паросочетание минимальной стоимости (ДП по маскам).
                std::unordered_map<uint32_t, std::pair<double, int>> memo;
                auto solve = [&](auto&& self, uint32_t mask) -> double {
                    if (!mask) return 0.0;
                    auto it = memo.find(mask);
                    if (it != memo.end()) return it->second.first;
                    int i = 0;
                    while (!(mask & (1u << i))) ++i;
                    double best = INF;
                    int partner = -1;
                    for (int j = i + 1; j < n; ++j) {
                        if (!(mask & (1u << j))) continue;
                        const double c = pairCost(i, j)
                            + self(self, mask & ~(1u << i) & ~(1u << j));
                        if (c < best) { best = c; partner = j; }
                    }
                    memo[mask] = { best, partner };
                    return best;
                    };

                const uint32_t full = (1u << n) - 1;
                double best = INF;
                for (int i = 0; i < n; ++i) {
                    for (int j = i + 1; j < n; ++j) {
                        const double c = solve(solve, full & ~(1u << i) & ~(1u << j))
                            + std::min(startPenalty(odd[i]), startPenalty(odd[j]));
                        if (c < best) { best = c; s = i; t = j; }
                    }
                }
                uint32_t mask = full & ~(1u << s) & ~(1u << t);
                while (mask) {
                    int i = 0;
                    while (!(mask & (1u << i))) ++i;
                    solve(solve, mask);
                    const int j = memo[mask].second;
                    pairs.push_back({ i, j });
                    mask &= ~(1u << i) & ~(1u << j);
                }
            }
            else {
                // Очень сложный скелет: жадно.
                std::vector<std::pair<int, int>> all;
                for (int i = 0; i < n; ++i)
                    for (int j = i + 1; j < n; ++j) all.push_back({ i, j });
                std::sort(all.begin(), all.end(), [&](const auto& a, const auto& b) {
                    return d[a.first][a.second] < d[b.first][b.second];
                    });
                std::vector<char> used(n, 0);
                for (const auto& p : all) {
                    if (used[p.first] || used[p.second]) continue;
                    used[p.first] = used[p.second] = 1;
                    pairs.push_back(p);
                }
                s = pairs.back().first;
                t = pairs.back().second;
                pairs.pop_back();
            }

            for (const auto& p : pairs) {
                const int i = p.first, j = p.second;
                if (d[i][j] > liftCost) {
                    links_.push_back({ -1, odd[i], odd[j] });
                    continue;
                }
                for (int node = odd[j]; node != odd[i];) {
                    const int e = via[i][node];
                    links_.push_back({ e, g_.edges[e].a, g_.edges[e].b });
                    node = g_.edges[e].a == node ? g_.edges[e].b : g_.edges[e].a;
                }
            }

            start = odd[s];
            end = odd[t];
            if (startPenalty(end) < startPenalty(start)) {
                std::swap(start, end);
            }
        }

        void prepareDarts() {
            const size_t count = links_.size() * 2;
            partner_.assign(count, -1);
            heading_.assign(count, { 0.0, 0.0 });
            at_.assign(g_.nodes.size(), {});
            const double probe = 3.0 * g_.strokeRadius;

            for (size_t i = 0; i < links_.size(); ++i) {
                const Link& l = links_[i];
                at_[l.u].push_back(static_cast<int>(2 * i));
                at_[l.v].push_back(static_cast<int>(2 * i + 1));
                if (l.edge < 0) continue;
                const auto& p = g_.edges[l.edge].points;
                heading_[2 * i] = headingOf(p, probe);
                heading_[2 * i + 1] = headingOf({ p.rbegin(), p.rend() }, probe);
            }
        }

        // Угол поворота пера при переходе a -> b: 0 = прямо, PI = разворот.
        double turn(int a, int b) const {
            if (links_[a / 2].edge < 0 || links_[b / 2].edge < 0) return PI / 2;
            const double dot = -(heading_[a].x * heading_[b].x + heading_[a].y * heading_[b].y);
            return std::acos(std::clamp(dot, -1.0, 1.0));
        }

        double matchDarts(std::vector<int> darts, std::vector<std::pair<int, int>>& out) const {
            out.clear();
            if (darts.size() < 2) return 0.0;
            const int a = darts.front();
            darts.erase(darts.begin());

            double best = INF;
            std::vector<std::pair<int, int>> sub;
            for (size_t i = 0; i < darts.size(); ++i) {
                std::vector<int> rest = darts;
                rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(i));
                const double c = turn(a, darts[i]) + matchDarts(rest, sub);
                if (c < best) { best = c; out = sub; out.push_back({ a, darts[i] }); }
            }
            if (darts.size() % 2 == 0) {   // a может остаться без пары
                const double c = matchDarts(darts, sub);
                if (c < best) { best = c; out = sub; }
            }
            return best;
        }

        // После balance() нечётными остаются только начало и конец маршрута.
        void pairDarts() {
            for (int n : nodes_) {
                std::vector<int> darts = at_[n];
                std::vector<std::pair<int, int>> pairs;
                if (darts.size() <= 10) {
                    matchDarts(darts, pairs);
                }
                else {
                    while (darts.size() > 1) {
                        size_t bi = 0, bj = 1;
                        for (size_t i = 0; i < darts.size(); ++i)
                            for (size_t j = i + 1; j < darts.size(); ++j)
                                if (turn(darts[i], darts[j]) < turn(darts[bi], darts[bj])) { bi = i; bj = j; }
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

        // Разбиение на маршруты по текущим парам (сначала открытые).
        std::vector<std::vector<int>> traceTrails() const {
            std::vector<std::vector<int>> trails;
            std::vector<char> used(links_.size(), 0);
            auto follow = [&](int d) {
                std::vector<int> seq;
                while (d >= 0 && !used[d / 2]) {
                    used[d / 2] = 1;
                    seq.push_back(d);
                    d = partner_[d ^ 1];
                }
                if (!seq.empty()) trails.push_back(std::move(seq));
                };
            for (size_t d = 0; d < partner_.size(); ++d) if (partner_[d] < 0) follow(static_cast<int>(d));
            for (size_t d = 0; d < partner_.size(); ++d) follow(static_cast<int>(d));
            return trails;
        }

        // Вшиваем кольца в общий маршрут, выбирая самую «плавную» пересадку.
        void mergeTrails() {
            for (;;) {
                const auto trails = traceTrails();
                if (trails.size() <= 1) return;

                std::vector<int> owner(links_.size(), -1);
                for (size_t t = 0; t < trails.size(); ++t)
                    for (int d : trails[t]) owner[d / 2] = static_cast<int>(t);

                double best = INF;
                std::vector<std::pair<int, int>> apply;   // (dart, новая пара)

                for (int n : nodes_) {
                    for (int a : at_[n]) {
                        const int b = partner_[a];
                        if (b < 0) continue;
                        for (int c : at_[n]) {
                            if (owner[a / 2] == owner[c / 2]) continue;
                            const int d = partner_[c];
                            if (d >= 0) {
                                const double delta = turn(a, c) + turn(b, d)
                                    - turn(a, b) - turn(c, d);
                                if (delta < best) {
                                    best = delta;
                                    apply = { {a, c}, {c, a}, {b, d}, {d, b} };
                                }
                            }
                            else {
                                const double delta = turn(a, c) - turn(a, b);
                                if (delta < best) {
                                    best = delta;
                                    apply = { {a, c}, {c, a}, {b, -1} };
                                }
                            }
                        }
                    }
                }
                if (apply.empty()) return;
                for (const auto& p : apply) partner_[p.first] = p.second;
            }
        }

        std::vector<Point> pointsOf(int dart) const {
            auto p = g_.edges[links_[dart / 2].edge].points;
            if (dart & 1) std::reverse(p.begin(), p.end());
            return p;
        }

        // Где «реально» начинается/заканчивается рисование для данного dart.
        // Для обычного ребра — его начало/конец. Для лифта (перелёта) —
        // соответственно точка прибытия / точка отбытия (до перелёта).
        int dartStartPos(int d) const {
            const Link& l = links_[d / 2];
            if (l.edge < 0) return (d & 1) ? l.u : l.v;  // лифт: куда прибыли
            return (d & 1) ? l.v : l.u;                  // ребро: откуда вышли
        }
        int dartEndPos(int d) const {
            const Link& l = links_[d / 2];
            if (l.edge < 0) return (d & 1) ? l.v : l.u;  // лифт: откуда улетели
            return (d & 1) ? l.u : l.v;                  // ребро: куда пришли
        }

        std::vector<PenStroke> emit() const {
            std::vector<PenStroke> result;
            for (auto seq : traceTrails()) {
                const bool cycle = partner_[seq.front()] >= 0;

                if (cycle) {
                    // Если есть перелёт — разрываем кольцо на нём.
                    auto lift = std::find_if(seq.begin(), seq.end(),
                        [&](int d) { return links_[d / 2].edge < 0; });
                    if (lift != seq.end()) std::rotate(seq.begin(), lift, seq.end());
                }
                else {
                    const int from = dartStartPos(seq.front());
                    const int to = dartEndPos(seq.back());
                    if (startPenalty(to) < startPenalty(from)) {
                        std::reverse(seq.begin(), seq.end());
                        for (int& d : seq) d ^= 1;
                    }
                }

                PenStroke stroke;
                auto flush = [&]() {
                    if (stroke.points.size() >= 2) {
                        stroke.closed = dist(stroke.points.front(), stroke.points.back()) < 1e-6;
                        result.push_back(std::move(stroke));
                    }
                    stroke = {};
                    };
                for (int d : seq) {
                    if (links_[d / 2].edge < 0) { flush(); continue; }
                    const auto p = pointsOf(d);
                    stroke.points.insert(stroke.points.end(),
                        p.begin() + (stroke.points.empty() ? 0 : 1), p.end());
                }
                flush();

                // Замкнутый контур («o») начинаем сверху и ведём против часовой.
                if (cycle && result.size() == 1 && result[0].closed) orientRing(result[0]);
            }
            return result;
        }

        void orientRing(PenStroke& s) const {
            auto& p = s.points;
            p.pop_back();
            double area = 0.0;
            for (size_t i = 0; i < p.size(); ++i) {
                const Point& a = p[i];
                const Point& b = p[(i + 1) % p.size()];
                area += a.x * b.y - b.x * a.y;
            }
            if ((area > 0.0) != cfg_.flipY) std::reverse(p.begin(), p.end());

            auto startCost = [&](const Point& q) {
                const double down = cfg_.flipY ? top_ - q.y : q.y - top_;
                return down + 0.25 * (q.x - minX_);
                };
            const auto first = std::min_element(p.begin(), p.end(),
                [&](const Point& a, const Point& b) { return startCost(a) < startCost(b); });
            std::rotate(p.begin(), first, p.end());
            p.push_back(p.front());
        }

        const SkeletonGraph& g_;
        const RouterConfig& cfg_;
        const std::vector<int>& nodes_;
        const std::vector<int>& edges_;

        double minX_ = 0.0, top_ = 0.0, size_ = 0.0;
        std::vector<Link> links_;
        std::vector<int> degree_;
        std::vector<int> partner_;
        std::vector<Point> heading_;
        std::vector<std::vector<int>> at_;
    };

    // Точка («.», точка над «i») — маленький кружок.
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
    // Связные компоненты (система непересекающихся множеств).
    std::vector<int> root(graph.nodes.size());
    std::iota(root.begin(), root.end(), 0);
    auto find = [&](int x) {
        while (root[x] != x) x = root[x] = root[root[x]];
        return x;
        };
    for (const auto& e : graph.edges) root[find(e.a)] = find(e.b);

    struct Component { std::vector<int> nodes, edges; double length = 0.0; };
    std::unordered_map<int, size_t> index;
    std::vector<Component> components;
    for (int n = 0; n < static_cast<int>(graph.nodes.size()); ++n) {
        const auto it = index.emplace(find(n), components.size());
        if (it.second) components.emplace_back();
        components[it.first->second].nodes.push_back(n);
    }
    for (int e = 0; e < static_cast<int>(graph.edges.size()); ++e) {
        Component& c = components[index[find(graph.edges[e].a)]];
        c.edges.push_back(e);
        c.length += pathLength(graph.edges[e].points);
    }

    // Сначала крупные части, мелочь в конце (как человек ставит точки).
    std::stable_sort(components.begin(), components.end(),
        [](const Component& a, const Component& b) { return a.length > b.length; });

    std::vector<PenStroke> result;
    for (const auto& c : components) {
        if (c.length < graph.strokeRadius) {
            result.push_back(makeDot(graph.nodes[c.nodes.front()].pos, 0.5 * graph.strokeRadius));
            continue;
        }
        auto strokes = Router(graph, config, c.nodes, c.edges).run();
        for (auto& s : strokes) result.push_back(std::move(s));
    }
    return result;
}
