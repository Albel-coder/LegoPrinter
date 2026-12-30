#include "MotionCompiler.h"
#include "../config/ConfigIO.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace {

    void generatePreview(const ImageProfile& strokes,
        const std::string& path,
        double ppm,
        int margin,
        int lineWidth,
        int pointRadius) {
        if (strokes.contours.empty()) {
            return;
        }

        // Boundaries based on actual points
        double minX = std::numeric_limits<double>::infinity();
        double maxX = -std::numeric_limits<double>::infinity();
        double minY = std::numeric_limits<double>::infinity();
        double maxY = -std::numeric_limits<double>::infinity();

        for (const auto& c : strokes.contours) {
            for (const auto& p : c.points) {
                minX = std::min(minX, p.x);
                maxX = std::max(maxX, p.x);
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
            }
        }
        if (!(minX <= maxX) || !(minY <= maxY)) {
            return;
        }

        const int canvasW = static_cast<int>(std::ceil((maxX - minX) * ppm))
            + 2 * margin;
        const int canvasH = static_cast<int>(std::ceil((maxY - minY) * ppm))
            + 2 * margin;
        if (canvasW <= 0 || canvasH <= 0) {
            return;
        }

        cv::Mat canvas(canvasH, canvasW, CV_8UC3, cv::Scalar(255, 255, 255));

        auto toPx = [&](const Point& p) -> cv::Point {
            const int x = static_cast<int>(std::lround((p.x - minX) * ppm)) + margin;
            const int y = static_cast<int>(std::lround((maxY - p.y) * ppm)) + margin;
            return cv::Point(x, y);
        };

        for (const auto& c : strokes.contours) {
            if (c.points.empty()) {
                continue;
            }

            std::vector<cv::Point> px;
            px.reserve(c.points.size());
            for (const auto& p : c.points) {
                px.push_back(toPx(p));
            }

            if (px.size() >= 2) {
                cv::polylines(canvas,
                    std::vector<std::vector<cv::Point>>{px},
                    c.closed, cv::Scalar(0, 0, 0), lineWidth, cv::LINE_AA);
            }
            for (const auto& p : px) {
                cv::circle(canvas, p, pointRadius, cv::Scalar(0, 0, 255), -1);
            }
        }

        cv::imwrite(path, canvas);
    }

} // namespace

MotionCompiler::MotionCompiler() : config{} {}
MotionCompiler::MotionCompiler(Config config) : config(std::move(config)) {}
MotionCompiler::~MotionCompiler() = default;

bool MotionCompiler::compileImageProfiles(const std::string& inputImage,
    const std::string& outputGcode) const {
    ImageProcessor imageProcessor(config.image);

    cv::Mat image;
    if (!imageProcessor.loadImage(inputImage, image)) {
        return false;
    }

    const double scale = config.outputWidthMm
        ? *config.outputWidthMm / static_cast<double>(image.cols)
        : config.scale;
    const double wMm = static_cast<double>(image.cols) * scale;
    const double hMm = static_cast<double>(image.rows) * scale;

    cv::Mat field = imageProcessor.buildField(image);

    ImageProfile profile = imageProcessor.extractContours(field, image, scale);
    if (profile.contours.empty()) {
        return false;
    }

    PathSimplifier simplifier(config.path);
    ImageProfile simplified = simplifier.simplify(profile);

    ContourOrganizer organizer(config.organizer);
    ImageProfile strokes = organizer.planStrokes(simplified, config.image.flipY);
    if (strokes.contours.empty()) {
        return false;
    }

    GCodeConfig gcodeCfg = config.gcode;
    gcodeCfg.widthMm = wMm;
    gcodeCfg.heightMm = hMm;
    gcodeCfg.rdpEpsilonMm = config.path.rdpEpsilonMm;

    GCodeWriter writer(gcodeCfg);
    if (!writer.write(strokes, outputGcode)) {
        return false;
    }

    // We generate the preview based on the FINAL strokes — what actually gets printed.
    if (config.generatePreview && !config.previewPath.empty()) {
        generatePreview(strokes, config.previewPath,
            config.previewPpm, config.previewMarginPx,
            config.previewLineWidth, config.previewPointRadius);
    }

    return true;
}

bool MotionCompiler::compileCode(const std::string&,
    const std::string&) const {
    return false;
}

bool MotionCompiler::loadConfig(const std::string& path) {
    return ConfigIO::load(path, config);
}

bool MotionCompiler::saveConfig(const std::string& path) const {
    return ConfigIO::save(path, config);
}
