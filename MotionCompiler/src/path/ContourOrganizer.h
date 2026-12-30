#pragma once

#include "../model/ImageProfile.h"

#include <vector>

class ContourOrganizer {
public:
    enum class OrderMode { Reading, Nearest };

    struct Config {
        OrderMode order = OrderMode::Reading;

        // Infill spacing (mm).
        double fillStepMm = 3.0;

        // Minimum length of an infill segment (mm) — micro-segments
        // shorter than this are discarded.
        double fillMinLineMm = 0.001;

        // Skeletonization
        double skelResolutionMm = 0.0;     // 0 = auto (based on line thickness)
        double skelSimplifyMm = 0.05;
        int skelMaxRasterSide = 1024;

        // Skeleton cleaning, in units of line thickness (see SkeletonConfig).
        double skelSpurRatio = 1.0;
        double skelJunctionMergeRatio = 1.0;

        // Maximum length for retracing over an already drawn path (in mm).
        // A higher value means fewer pen lifts, but lower quality (double lines).
        // 0 = never retrace (always lift the pen).
        double skelMaxRetraceMm = 2.0;

        // Color classification
        // Color anchors.
        Color colorPerimeter{ 0,   0,   0 };
        Color colorSkeleton{ 255, 0,   0 };
        Color colorFill{ 0,   0,   255 };

        // Tolerance for anchor matching (Euclidean distance in RGB space, 0–441).
        // A higher value makes the matching more forgiving of anti-aliasing and JPEG noise.
        // If no anchor falls within this tolerance, the system falls back
        // to classification based on hue (the dominant color channel).
        int colorTolerance = 80;

        // Minimum saturation (max–min of the channels) required to consider
        // a color to be a color. Below this threshold > gray/black > Perimeter.
        int colorMinChroma = 30;

        // Debugging: print the color and selected mode to stderr
        // for each root contour.
        bool debugLogColor = false;
    };

    ContourOrganizer() : ContourOrganizer(Config{}) {}
    explicit ContourOrganizer(Config config);

    ImageProfile planStrokes(const ImageProfile& profile, bool flipY) const;

private:
    enum class Mode { Perimeter, Skeleton, Fill };

    std::vector<size_t> readingOrder(const ImageProfile& profile, bool flipY) const;

    Mode modeFor(const Color& c) const;

    void emitClosed(ImageProfile& result,
        const std::vector<Point>& ring,
        Point& pos) const;

    void emitOpen(ImageProfile& result,
        std::vector<Point> pts,
        Point& pos) const;

    void emitSkeleton(ImageProfile& result,
        const std::vector<std::vector<Point>>& rings,
        bool flipY,
        Point& pos) const;

    std::vector<std::vector<Point>> generateFillLines(
        const std::vector<std::vector<Point>>& rings,
        double stepMm) const;

    Config config;
};
