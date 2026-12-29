#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// Люфт с просмотром вперёд. Мотор = перо + dir * gap / 2.
// Весь штрих известен заранее, поэтому разворот находится ТОЧНО в крайней точке,
// а не после того, как перо уже "потеряло" часть пути назад.
namespace backlash {

    struct Reversal {
        size_t first = 0;    // окно [first, last]: ось пера стоит, мотор идёт по зазору
        size_t peak = 0;
        size_t last = 0;
        int newDir = 0;
    };

    struct AxisPlan {
        int firstDir = 0;    // 0 = ось в этом штрихе не движется
        std::vector<Reversal> reversals;
    };

    // p - координата пера по оси вдоль пути. Крайние точки перед разворотом
    // подрезаются не больше чем на clip: так появляется участок, где ось стоит,
    // и зазор выбирается, пока вторая ось продолжает рисовать.
    //
    // Если участок при обычной подрезке короче needLen (перу пришлось бы встать),
    // подрезка растёт, но не больше maxClip. Если и это не спасает остановку
    // (короче minLen), точностью зря не жертвуем и оставляем обычную.
    inline AxisPlan analyze(std::vector<double>& p, const std::vector<double>& s,
        double minMove, double clip, double maxClip, double needLen, double minLen)
    {
        AxisPlan plan;
        const std::vector<double> src = p;
        const size_t n = src.size();

        std::vector<std::pair<size_t, int>> turns;   // крайняя точка, старое направление
        int dir = 0;
        size_t ext = 0;
        for (size_t i = 1; i < n; ++i) {
            if (dir == 0) {
                if (std::abs(src[i] - src[0]) > minMove) {
                    dir = src[i] > src[0] ? 1 : -1;
                    plan.firstDir = dir;
                    ext = i;
                }
            }
            else if ((src[i] - src[ext]) * dir >= 0) ext = i;
            else if ((src[ext] - src[i]) * dir > minMove) {
                turns.push_back({ ext, dir });
                dir = -dir;
                ext = i;
            }
        }

        for (size_t t = 0; t < turns.size(); ++t) {
            const size_t k = turns[t].first;
            const int d = turns[t].second;
            const double prev = t ? src[turns[t - 1].first] : src[0];
            const double next = t + 1 < turns.size() ? src[turns[t + 1].first] : src[ext];
            // мелкую деталь не срезаем: не больше 30% её размаха
            const double limit = 0.3 * std::min(std::abs(src[k] - prev), std::abs(next - src[k]));
            const double base = std::min(clip, limit);

            double hold = src[k];
            size_t a = k, b = k;
            auto window = [&](double eps) {
                hold = src[k] - d * eps;
                a = b = k;
                while (a > 0 && (src[a - 1] - hold) * d >= 0) --a;
                while (b + 1 < n && (src[b + 1] - hold) * d >= 0) ++b;
                return s[b] - s[a];
                };
            double eps = base, len = window(eps);
            const double top = std::min(maxClip, limit);
            while (len < needLen && eps < top) {
                eps = std::min(top, eps + 0.5);
                len = window(eps);
            }
            if (len < minLen) window(base);
            for (size_t j = a; j <= b; ++j)
                if ((p[j] - hold) * d > 0) p[j] = hold;

            plan.reversals.push_back({ a, k, b, -d });
        }
        return plan;
    }

    // Профиль выбора зазора: треть времени разгон, треть ход, треть торможение.
    inline double takeupTime(double gap, double vmax, double accel) {
        return std::max(1.5 * gap / vmax, std::sqrt(4.5 * gap / accel));
    }

    inline double takeupShape(double u) {
        if (u <= 0.0) return 0.0;
        if (u >= 1.0) return 1.0;
        if (u < 1.0 / 3.0) return 2.25 * u * u;
        if (u < 2.0 / 3.0) return 0.25 + 1.5 * (u - 1.0 / 3.0);
        return 1.0 - 2.25 * (1.0 - u) * (1.0 - u);
    }

} // namespace backlash
