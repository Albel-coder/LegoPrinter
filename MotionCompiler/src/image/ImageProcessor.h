#pragma once

#include "../model/ImageProfile.h"

#include <opencv2/core.hpp>

#include <string>

class ImageProcessor {
public:
    enum class ColorMode {
        Red,     // only red pixels (legacy behavior)
        Black,   // only black (based on the max channel)
        Dark,    // dark (in terms of brightness)
        Multi    // all non-white pixels are for color mode
    };

    struct Config {
        // Which pixels to consider part of the drawing.
        // Multi - used by default so that each contour
        // received its color and underwent color processing.
        ColorMode colorMode = ColorMode::Multi;
        int blackThreshold = 128;
        int redHueLow = 10;
        int redHueHigh = 160;

        // Pixel -> mm transformation
        bool flipY = true;
        double originX = 6.0;
        double originY = 6.0;

        // Extracting contours
        int upscale = 8;
        int maxUpscaledSide = 6000;
        double minAreaPx2 = 0.1;
        double minAreaMm2 = 0.1;
        bool printHoles = true;

        // --- Multi-mode: chromaticity and darkness thresholds ---
        // spread = max(R,G,B) - min(R,G,B)
        // spread > multiSpreadThreshold  -> pixel is chromatic
        // max(R,G,B) < multiDarkThreshold -> pixel is dark
        int multiSpreadThreshold = 30;
        int multiDarkThreshold = 200;

        // --- Contour color sampling ---
        // The thickness of the strip along the contour over which the color is averaged.
        int colorSampleThickness = 3;
        // Pixels with an inkiness (field) value below the threshold are ignored.
        double colorWeightThreshold = 0.3;
    };

    explicit ImageProcessor(Config config = {});

    // Loads and normalizes to CV_8UC3 BGR.
    bool loadImage(const std::string& filename, cv::Mat& image) const;

    // Creates a drawing field in [0,1], CV_32F.
    cv::Mat buildField(const cv::Mat& image) const;

    // colorImage (BGR) — the source image used to calculate the average
    // color of each contour. If empty, color will remain {0,0,0}.
    ImageProfile extractContours(const cv::Mat& field,
        const cv::Mat& colorImage,
        double scale) const;

private:
    Config config;
};
