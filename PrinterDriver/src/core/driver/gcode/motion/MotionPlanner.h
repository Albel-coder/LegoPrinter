#pragma once

#include <cstdint>
#include <vector>

namespace motion {

    // Все скорости в шагах/с, ускорения в шагах/с^2, длины в шагах.
    struct PlannerConfig {
        double maxAccel = 1000.0;
        double junctionDeviation = 3.0;    // допуск скругления на стыке, шагов
        double maxVelocity = 1200.0;
        double junctionMinFactor = 0.0;
    };

    // Отрезок в координатах МОТОРОВ.
    struct MoveSegment {
        int32_t dx = 0;
        int32_t dy = 0;
        double  length = 0.0;
        double  requestedVelocity = 0.0;
        double  accel = 0.0;               // 0 = cfg.maxAccel
        double  maxExitVelocity = 1e9;     // потолок скорости в конце отрезка
    };

    struct PlannedSegment {
        double vEntry = 0.0;
        double vExit = 0.0;
        double vPeak = 0.0;
        double accel = 0.0;
        double tAcc = 0.0;
        double tCruise = 0.0;
        double tDec = 0.0;
        double durationSec = 0.0;
    };

    struct ProfileTiming {
        double duration = 0.0;
        double vPeak = 0.0;
        double tAcc = 0.0;
        double tCruise = 0.0;
        double tDec = 0.0;
    };

    class MotionPlanner {
    public:
        explicit MotionPlanner(const PlannerConfig& cfg);

        // Планирует цепочку, которая начинается и заканчивается остановкой.
        std::vector<PlannedSegment> plan(const std::vector<MoveSegment>& segments) const;

        static ProfileTiming computeProfile(
            double length, double vIn, double vOut,
            double vMax, double maxAccel);

    private:
        PlannerConfig cfg;

        double junctionVelocity(const MoveSegment& a, const MoveSegment& b) const;
    };

} // namespace motion
