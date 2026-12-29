#pragma once

#include "../model/Point.h"

#include <vector>

// Скелет буквы как граф: узлы (концы и перекрёстки) и рёбра-полилинии.
struct SkeletonNode {
    Point pos;
};

struct SkeletonEdge {
    int a = -1;                  // узел в points.front()
    int b = -1;                  // узел в points.back()
    std::vector<Point> points;   // мм
};

struct SkeletonGraph {
    std::vector<SkeletonNode> nodes;
    std::vector<SkeletonEdge> edges;
    double strokeRadius = 0.0;   // типичная полутолщина линии, мм
};

struct SkeletonConfig {
    double resolutionMm = 0.0;    // 0 = авто (около 20 px на толщину линии)
    double simplifyMm = 0.05;
    int maxRasterSide = 1024;

    // Отросток удаляется, если выступает из перекрёстка меньше чем
    // на spurRatio * полутолщина линии.
    double spurRatio = 1.0;

    // Два перекрёстка сливаются в один, если расстояние между ними меньше
    // junctionMergeRatio * толщина линии.
    double junctionMergeRatio = 1.0;
};

// rings: внешний контур и дыры (мм), без дублирования замыкающей точки.
SkeletonGraph buildSkeletonGraph(const std::vector<std::vector<Point>>& rings,
    const SkeletonConfig& config);
