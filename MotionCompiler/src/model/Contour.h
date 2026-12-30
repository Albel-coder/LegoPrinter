#pragma once

#include "Point.h"
#include <vector>

struct Color {
    unsigned char r = 0;
    unsigned char g = 0;
    unsigned char b = 0;
};

struct Contour {
    // Final points for drawing (mm, after RDP).
    // For closed contours, the closing point is NOT duplicated here —
    // that is handled by ContourOrganizer::planStrokes.
    std::vector<Point> points;

    // Raw points immediately after extractContours (before RDP), mm.
    std::vector<Point> sourcePoints;

    // Area of ​​the polygon defined by sourcePoints, in mm * mm.
    double area = 0.0;

    // Index of the parent in ImageProfile, or -1 for an outer contour.
    int parent = -1;

    bool closed = true;

    // Average color of the pattern inside the contour (RGB).
    // Populated by ImageProcessor::extractContours.
    Color color;
};
