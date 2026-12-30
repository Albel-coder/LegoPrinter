#pragma once

#include "../model/ImageProfile.h"

#include <vector>

struct PathSimplificationConfig {
    double rdpEpsilonMm = 0.50;
};

class PathSimplifier {
public:
    explicit PathSimplifier(PathSimplificationConfig config = {});

    Contour simplify(const Contour& contour) const;
    ImageProfile simplify(const ImageProfile& profile) const;

    // Public for testing purposes and for ContourOrganizer.
    static double pointLineDistance(const Point& p, const Point& a, const Point& b);
    static std::vector<Point> simplifyOpen(const std::vector<Point>& points, double epsilon);
    static std::vector<Point> simplifyClosed(const std::vector<Point>& points, double epsilon);

private:
    static void rdp(const std::vector<Point>& input,
        double epsilon,
        std::vector<Point>& output);

    PathSimplificationConfig config;
};
