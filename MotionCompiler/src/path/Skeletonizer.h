#pragma once

#include "../model/Point.h"

#include <vector>

// The skeleton of a letter represented as a graph: nodes (endpoints and junctions) and edges (polylines).
struct SkeletonNode {
    Point pos;
};

struct SkeletonEdge {
    int a = -1;                  // node at points.front()
    int b = -1;                  // node at points.back()
    std::vector<Point> points;   // mm
};

struct SkeletonGraph {
    std::vector<SkeletonNode> nodes;
    std::vector<SkeletonEdge> edges;
    double strokeRadius = 0.0;   // typical half-thickness of a line, mm
};

struct SkeletonConfig {
    double resolutionMm = 0.0;    // 0 = auto (approx. 20 px for line thickness)
    double simplifyMm = 0.05;
    int maxRasterSide = 1024;

    // A spur is removed if it extends from an intersection by less than
    // spurRatio * half the line thickness.
    double spurRatio = 1.0;

    // Two intersections merge into one if the distance between them is less than
    // junctionMergeRatio * line thickness.
    double junctionMergeRatio = 1.0;
};

// rings: outer contour and holes (mm), without duplicating the closing point.
SkeletonGraph buildSkeletonGraph(const std::vector<std::vector<Point>>& rings,
    const SkeletonConfig& config);
