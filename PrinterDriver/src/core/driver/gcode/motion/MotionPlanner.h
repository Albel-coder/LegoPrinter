#pragma once

#include <cstddef>
#include <vector>

// Планировщик пути: геометрия -> потолки скорости -> s(t).
// Длины в шагах (градусах мотора), скорости в шагах/с, ускорения в шагах/с^2.
namespace motion {

    struct Vec2 {
        double x = 0.0;
        double y = 0.0;
    };

    struct PlannerConfig {
        double maxAccel = 1000.0;
        double maxVelocity = 1200.0;
        double lateralAccel = 1500.0;      // центростремительное: задаёт скорость на поворотах
        double curveWindow = 8.0;          // база измерения кривизны
        double simplifyTolerance = 0.5;    // убирает мелкий "шум" контура
        double sampleStep = 1.0;           // шаг дискретизации пути
        double cornerRound = 0.0;          // на сколько можно уйти от вершины, скругляя острый угол
    };

    struct Path {
        std::vector<Vec2>   pts;
        std::vector<double> s;             // длина дуги до точки
        std::vector<double> vmax;          // потолок скорости в точке
        size_t size() const { return pts.size(); }
    };

    // Отрезок poly[i] -> poly[i+1] идёт с подачей feed[i].
    Path buildPath(const std::vector<Vec2>& poly, const std::vector<double>& feed, const PlannerConfig& cfg);

    // Прямой и обратный проход: старт и финиш с нулевой скоростью.
    std::vector<double> planSpeeds(const Path& path, double accel);

    // Время прохождения интервала [i, i+1].
    double intervalTime(const Path& path, const std::vector<double>& v, size_t i, double accel);

    // s(t) с шагом dt; dwell[i] - выдержка на месте в точке i.
    std::vector<double> sampleArc(const Path& path, const std::vector<double>& v,
        const std::vector<double>& dwell, double accel, double dt);

    // Скользящее среднее (ограничивает рывок). Результат длиннее входа на window-1.
    std::vector<double> movingAverage(const std::vector<double>& x, size_t window);

    // Трапеция "из нуля в ноль": минимальное время и доля пути в момент t.
    double moveTime(double dist, double vmax, double accel);
    double moveFraction(double dist, double vmax, double accel, double t);

} // namespace motion
