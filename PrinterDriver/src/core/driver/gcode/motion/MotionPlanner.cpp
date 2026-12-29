#include "MotionPlanner.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace motion {
    namespace {

        double dist(const Vec2& a, const Vec2& b) { return std::hypot(b.x - a.x, b.y - a.y); }

        double distToSegment(const Vec2& p, const Vec2& a, const Vec2& b) {
            const double dx = b.x - a.x, dy = b.y - a.y;
            const double l2 = dx * dx + dy * dy;
            double t = l2 > 1e-12 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0.0;
            t = std::min(1.0, std::max(0.0, t));
            return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
        }

        // Дуглас-Пекер: индексы точек, которые нужно оставить
        std::vector<size_t> simplify(const std::vector<Vec2>& p, double tol) {
            std::vector<char> keep(p.size(), 0);
            keep.front() = keep.back() = 1;
            std::vector<std::pair<size_t, size_t>> stack{ { 0, p.size() - 1 } };
            while (!stack.empty()) {
                const size_t a = stack.back().first, b = stack.back().second;
                stack.pop_back();
                double worst = tol;
                size_t idx = 0;
                for (size_t i = a + 1; i < b; ++i) {
                    const double d = distToSegment(p[i], p[a], p[b]);
                    if (d > worst) { worst = d; idx = i; }
                }
                if (idx) {
                    keep[idx] = 1;
                    stack.push_back({ a, idx });
                    stack.push_back({ idx, b });
                }
            }
            std::vector<size_t> out;
            for (size_t i = 0; i < p.size(); ++i) if (keep[i]) out.push_back(i);
            return out;
        }

        // Острые углы заменяются дугой (кривая Безье). Отклонение от вершины не больше d,
        // а заход на дугу не длиннее 40% соседнего отрезка: мелкие детали не "съедаются".
        void roundCorners(std::vector<Vec2>& p, std::vector<double>& feed, double d) {
            if (d <= 0.0 || p.size() < 3) return;
            std::vector<Vec2> out{ p.front() };
            std::vector<double> outFeed;
            auto add = [&](const Vec2& q, double f) {
                if (dist(out.back(), q) < 1e-9) return;
                out.push_back(q);
                outFeed.push_back(f);
                };
            for (size_t i = 1; i + 1 < p.size(); ++i) {
                const Vec2 v = p[i];
                const double la = dist(p[i - 1], v), lb = dist(v, p[i + 1]);
                const double ax = (v.x - p[i - 1].x) / la, ay = (v.y - p[i - 1].y) / la;
                const double bx = (p[i + 1].x - v.x) / lb, by = (p[i + 1].y - v.y) / lb;
                const double angle = std::atan2(std::abs(ax * by - ay * bx), ax * bx + ay * by);
                // пологие изломы не трогаем; разворот "назад по себе" скруглить нельзя
                if (angle < 0.35 || angle > 2.8) { add(v, feed[i - 1]); continue; }

                const double t = std::min({ 2.0 * d / std::sin(angle / 2.0), 0.4 * la, 0.4 * lb });
                const Vec2 a{ v.x - ax * t, v.y - ay * t }, b{ v.x + bx * t, v.y + by * t };
                add(a, feed[i - 1]);
                const int n = std::max(3, static_cast<int>(std::ceil(2.0 * t)));
                for (int k = 1; k <= n; ++k) {
                    const double u = double(k) / n, w0 = (1 - u) * (1 - u), w1 = 2 * u * (1 - u), w2 = u * u;
                    add({ w0 * a.x + w1 * v.x + w2 * b.x, w0 * a.y + w1 * v.y + w2 * b.y },
                        k <= n / 2 ? feed[i - 1] : feed[i]);
                }
            }
            add(p.back(), feed.back());
            p = std::move(out);
            feed = std::move(outFeed);
        }

        Vec2 pointAt(const Path& path, double s) {
            if (s <= 0.0) return path.pts.front();
            if (s >= path.s.back()) return path.pts.back();
            const size_t i = std::upper_bound(path.s.begin(), path.s.end(), s) - path.s.begin();
            const double f = (s - path.s[i - 1]) / (path.s[i] - path.s[i - 1]);
            const Vec2& a = path.pts[i - 1];
            const Vec2& b = path.pts[i];
            return { a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f };
        }

    } // namespace

    Path buildPath(const std::vector<Vec2>& poly, const std::vector<double>& feed, const PlannerConfig& cfg) {
        Path path;
        if (poly.empty()) return path;
        path.pts.push_back(poly.front());
        path.s.push_back(0.0);
        path.vmax.push_back(cfg.maxVelocity);
        if (poly.size() < 2) return path;

        const auto keep = simplify(poly, cfg.simplifyTolerance);
        std::vector<Vec2> line{ poly.front() };
        std::vector<double> lineFeed;
        for (size_t k = 1; k < keep.size(); ++k) {
            const Vec2 b = poly[keep[k]];
            if (dist(line.back(), b) < 1e-9) continue;
            double v = cfg.maxVelocity;
            for (size_t i = keep[k - 1]; i < keep[k]; ++i) v = std::min(v, feed[i]);
            line.push_back(b);
            lineFeed.push_back(v);
        }
        roundCorners(line, lineFeed, cfg.cornerRound);

        for (size_t k = 1; k < line.size(); ++k) {
            const Vec2 a = line[k - 1], b = line[k];
            const double len = dist(a, b);
            const double v = lineFeed[k - 1];

            const int n = std::max(1, static_cast<int>(std::ceil(len / cfg.sampleStep)));
            const double s0 = path.s.back();
            path.vmax.back() = std::min(path.vmax.back(), v);
            for (int j = 1; j <= n; ++j) {
                const double f = double(j) / n;
                path.pts.push_back({ a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f });
                path.s.push_back(s0 + len * f);
                path.vmax.push_back(v);
            }
        }

        // Кривизна по хордам длиной window/2 до и после точки: видит и один острый
        // угол, и крутую дугу из множества коротких отрезков.
        const double h = cfg.curveWindow / 2.0;
        for (size_t i = 1; i + 1 < path.size(); ++i) {
            const Vec2 p = path.pts[i];
            const Vec2 a = pointAt(path, path.s[i] - h);
            const Vec2 b = pointAt(path, path.s[i] + h);
            const double ux = p.x - a.x, uy = p.y - a.y, vx = b.x - p.x, vy = b.y - p.y;
            if (std::hypot(ux, uy) < 0.3 || std::hypot(vx, vy) < 0.3) continue;
            const double angle = std::atan2(std::abs(ux * vy - uy * vx), ux * vx + uy * vy);
            if (angle > 0.02)
                path.vmax[i] = std::min(path.vmax[i], std::sqrt(cfg.lateralAccel * h / angle));
        }
        return path;
    }

    std::vector<double> planSpeeds(const Path& path, double accel) {
        std::vector<double> v = path.vmax;
        if (v.empty()) return v;
        v.front() = v.back() = 0.0;
        for (size_t i = 1; i < v.size(); ++i)
            v[i] = std::min(v[i], std::sqrt(v[i - 1] * v[i - 1] + 2.0 * accel * (path.s[i] - path.s[i - 1])));
        for (size_t i = v.size() - 1; i-- > 0; )
            v[i] = std::min(v[i], std::sqrt(v[i + 1] * v[i + 1] + 2.0 * accel * (path.s[i + 1] - path.s[i])));
        return v;
    }

    double intervalTime(const Path& path, const std::vector<double>& v, size_t i, double accel) {
        const double ds = path.s[i + 1] - path.s[i];
        const double sum = v[i] + v[i + 1];
        return sum > 1e-6 ? 2.0 * ds / sum : 2.0 * std::sqrt(ds / accel);
    }

    std::vector<double> sampleArc(const Path& path, const std::vector<double>& v,
        const std::vector<double>& dwell, double accel, double dt)
    {
        std::vector<double> out;
        double base = 0.0;
        size_t k = 0;
        auto fill = [&](double duration, auto&& f) {
            while (k * dt < base + duration) {
                out.push_back(f(std::max(0.0, k * dt - base)));
                ++k;
            }
            base += duration;
            };

        for (size_t i = 0; i < path.size(); ++i) {
            const double s0 = path.s[i];
            if (dwell[i] > 0.0) fill(dwell[i], [&](double) { return s0; });
            if (i + 1 == path.size()) break;

            const double s1 = path.s[i + 1];
            const double T = intervalTime(path, v, i, accel);
            if (v[i] + v[i + 1] > 1e-6) {
                const double a = (v[i + 1] * v[i + 1] - v[i] * v[i]) / (2.0 * (s1 - s0));
                fill(T, [&](double t) { return s0 + v[i] * t + 0.5 * a * t * t; });
            }
            else {
                fill(T, [&](double t) {
                    return t < T / 2 ? s0 + 0.5 * accel * t * t : s1 - 0.5 * accel * (T - t) * (T - t);
                    });
            }
        }
        out.push_back(path.s.back());
        return out;
    }

    std::vector<double> movingAverage(const std::vector<double>& x, size_t window) {
        if (x.empty() || window < 2) return x;
        const long n = static_cast<long>(x.size()), w = static_cast<long>(window);
        auto at = [&](long i) { return x[std::min(std::max(i, 0L), n - 1)]; };
        std::vector<double> out(n + w - 1);
        double sum = at(0) * w;
        for (long i = 0; i < n + w - 1; ++i) {
            sum += at(i) - at(i - w);
            out[i] = sum / w;
        }
        out.back() = x.back();
        return out;
    }

    double moveTime(double d, double vmax, double accel) {
        d = std::abs(d);
        if (d < 1e-9) return 0.0;
        return d >= vmax * vmax / accel ? d / vmax + vmax / accel : 2.0 * std::sqrt(d / accel);
    }

    double moveFraction(double d, double vmax, double accel, double t) {
        d = std::abs(d);
        const double T = moveTime(d, vmax, accel);
        if (t >= T || d < 1e-9) return 1.0;
        const double vp = std::min(vmax, std::sqrt(d * accel));
        const double ta = vp / accel;
        if (t < ta) return 0.5 * accel * t * t / d;
        if (t < T - ta) return (0.5 * accel * ta * ta + vp * (t - ta)) / d;
        return 1.0 - 0.5 * accel * (T - t) * (T - t) / d;
    }

} // namespace motion
