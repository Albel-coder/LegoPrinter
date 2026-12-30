#pragma once

#include "Skeletonizer.h"

#include <vector>

struct RouterConfig {
    // Maximum retrace length in mm. Retracing (pen going over already
    // drawn ink) is only acceptable for very short returns near junctions
    // where ink already overlaps. Longer retraces leave visible double
    // lines and degrade print quality.
    //
    // When the shortest path between two odd-degree skeleton nodes
    // exceeds this, the pen lifts instead (pen-up travel).
    //
    // Typical value: 1–3× the pen stroke width (2 × graph.strokeRadius).
    // 0 = never retrace (always lift between strokes, best quality,
    //     most pen-up moves).
    double maxRetraceMm = 2.0;

    bool flipY = true;   // true: the machine's Y-axis points upward
};

struct PenStroke {
    std::vector<Point> points;
    bool closed = false;
};

// Converts a skeleton graph into strokes in the order of printing.
std::vector<PenStroke> routeStrokes(const SkeletonGraph& graph, const RouterConfig& config);
