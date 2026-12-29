#pragma once

#include "Skeletonizer.h"

#include <vector>

struct RouterConfig {
    // Максимальная длина повторного прохода по уже нарисованному вместо
    // подъёма пера, в долях размера буквы. 0 = никогда не проходить повторно.
    double maxRetrace = 1.5;

    bool flipY = true;   // true: ось Y станка направлена вверх
};

struct PenStroke {
    std::vector<Point> points;
    bool closed = false;
};

// Превращает граф скелета в штрихи в порядке печати.
std::vector<PenStroke> routeStrokes(const SkeletonGraph& graph, const RouterConfig& config);
