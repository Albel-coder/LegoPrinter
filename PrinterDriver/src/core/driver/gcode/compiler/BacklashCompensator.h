#pragma once

#include <cmath>
#include <cstdint>

// Люфт одной оси. motor = pen + offset, offset зависит только от направления.
// backlashMm — ПОЛНЫЙ мёртвый ход (раньше фактически выбиралось 2x от значения).
class BacklashAxis {
public:
    BacklashAxis(double backlashMm, double stepsPerMm, double minFlipMm)
        : full_(toSteps(backlashMm* stepsPerMm))
        , minFlip_(toSteps(minFlipMm* stepsPerMm))
    {
    }

    // Вызывать перед отрезком from -> to (позиции пера, шаги).
    // Возвращает, сколько мотору пройти ОТДЕЛЬНО, до начала рисования.
    int32_t takeup(int32_t from, int32_t to) {
        if (to == from) return 0;
        if (dir_ == 0) {
            dir_ = to > from ? 1 : -1;
        }
        else {
            const int32_t back = dir_ * (extreme_ - to); // откат от крайней точки
            if (back <= 0) { extreme_ = to; return 0; }
            if (back < minFlip_) return 0;               // дрожание контура
            dir_ = -dir_;
        }
        extreme_ = to;
        const int32_t target = dir_ > 0 ? full_ / 2 : full_ / 2 - full_;
        const int32_t delta = target - offset_;
        offset_ = target;
        return delta;
    }

    int32_t offset() const { return offset_; }

private:
    static int32_t toSteps(double v) {
        return v > 0.0 ? static_cast<int32_t>(std::llround(v)) : 0;
    }

    int32_t full_;
    int32_t minFlip_;
    int32_t dir_ = 0;
    int32_t extreme_ = 0;
    int32_t offset_ = 0;
};
