#pragma once

#include "../image/ImageProcessor.h"
#include "../path/PathSimplifier.h"
#include "../path/ContourOrganizer.h"
#include "../gcode/GCodeWriter.h"

#include <optional>
#include <string>

class MotionCompiler {
public:
    struct Config {
        ImageProcessor::Config image;
        PathSimplificationConfig path;
        ContourOrganizer::Config organizer;
        GCodeConfig gcode;

        // Scale (mm per pixel). If outputWidthMm is specified, the scale is calculated.
        double scale = 2.0;
        std::optional<double> outputWidthMm;

        // Preview
        std::string previewPath = "preview.png";
        bool generatePreview = true;
        double previewPpm = 4.0;       // pixels per mm
        int previewMarginPx = 20;      // margins, px
        int previewLineWidth = 2;      // outline stroke thickness, px
        int previewPointRadius = 2;    // radius of the vertex point, px
    };

    MotionCompiler();
    explicit MotionCompiler(Config config);
    ~MotionCompiler();

    // Full pipeline: image -> field -> contours -> RDP -> order -> G-code.
    // Upon success (and if generatePreview is enabled), it writes a PNG preview.
    bool compileImageProfiles(const std::string& inputImage,
        const std::string& outputGcode) const;

    // Left as a placeholder for compatibility with the C API.
    bool compileCode(const std::string& inputFilename,
        const std::string& outputFilename) const;

    // --- Settings I/O ---
    // Loads settings from an INI-like file into this->config.
    // Unknown sections/keys are ignored; missing ones retain their
    // current values. Returns false if an error occurs during opening or parsing.
    bool loadConfig(const std::string& path);

    // Saves the current this->config to an INI-like file.
    bool saveConfig(const std::string& path) const;

private:
    Config config;
};
