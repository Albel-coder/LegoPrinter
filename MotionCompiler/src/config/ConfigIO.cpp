#include "ConfigIO.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace {

    // strings
    std::string trim(const std::string& s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) {
            ++a;
        }
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
            --b;
        }
        return s.substr(a, b - a);
    }

    std::string toLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
            [](unsigned char c) { 
                return static_cast<char>(std::tolower(c)); 
        });
        return s;
    }

    // parsing

    bool parseBool(const std::string& s, bool& out) {
        const std::string v = toLower(trim(s));
        if (v == "true" || v == "1" || v == "yes") { 
            out = true; 
            return true; 
        }
        if (v == "false" || v == "0" || v == "no") { 
            out = false; 
            return true; 
        }
        return false;
    }

    bool parseInt(const std::string& s, int& out) {
        const std::string v = trim(s);
        if (v.empty()) {
            return false;
        }
        try {
            size_t pos = 0;
            int val = std::stoi(v, &pos);
            if (pos != v.size()) {
                return false;
            }
            out = val;
            return true;
        }
        catch (...) { 
            return false; 
        }
    }

    bool parseDouble(const std::string& s, double& out) {
        const std::string v = trim(s);
        if (v.empty()) {
            return false;
        }
        try {
            size_t pos = 0;
            double val = std::stod(v, &pos);
            if (pos != v.size()) {
                return false;
            }
            out = val;
            return true;
        }
        catch (...) { 
            return false; 
        }
    }

    bool parseOptionalDouble(const std::string& s, std::optional<double>& out) {
        const std::string v = toLower(trim(s));
        if (v.empty() || v == "none") { 
            out = std::nullopt; 
            return true; 
        }
        double d = 0.0;
        if (!parseDouble(v, d)) {
            return false;
        }
        out = d;
        return true;
    }

    bool parseColor(const std::string& s, Color& out) {
        const std::string v = trim(s);
        std::vector<int> parts;
        size_t start = 0;
        while (start <= v.size()) {
            const size_t comma = v.find(',', start);
            std::string token = (comma == std::string::npos)
                ? v.substr(start) : v.substr(start, comma - start);
            token = trim(token);
            if (!token.empty()) {
                int n = 0;
                if (!parseInt(token, n)) {
                    return false;
                }
                parts.push_back(n);
            }
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
        if (parts.size() != 3) {
            return false;
        }
        auto clampByte = [](int v) -> unsigned char {
            return static_cast<unsigned char>(std::clamp(v, 0, 255));
        };
        out.r = clampByte(parts[0]);
        out.g = clampByte(parts[1]);
        out.b = clampByte(parts[2]);
        return true;
    }

    bool parseColorMode(const std::string& s, ImageProcessor::ColorMode& out) {
        const std::string v = toLower(trim(s));
        if (v == "red") { 
            out = ImageProcessor::ColorMode::Red;   
            return true; 
        }
        if (v == "black") { 
            out = ImageProcessor::ColorMode::Black; 
            return true; 
        }
        if (v == "dark") { 
            out = ImageProcessor::ColorMode::Dark;  
            return true; 
        }
        if (v == "multi") { 
            out = ImageProcessor::ColorMode::Multi; 
            return true; 
        }
        return false;
    }

    bool parseOrderMode(const std::string& s, ContourOrganizer::OrderMode& out) {
        const std::string v = toLower(trim(s));
        if (v == "reading") { 
            out = ContourOrganizer::OrderMode::Reading; 
            return true; 
        }
        if (v == "nearest") { 
            out = ContourOrganizer::OrderMode::Nearest; 
            return true; 
        }
        return false;
    }

    // formatting

    std::string formatDouble(double v) {
        // Shortest round-trip representation (C++17).
        char buf[64];
        auto res = std::to_chars(buf, buf + sizeof(buf), v);
        if (res.ec == std::errc()) {
            return std::string(buf, res.ptr);
        }
        // Fallback for compilers without FP support in to_chars.
        std::snprintf(buf, sizeof(buf), "%.17g", v);
        return buf;
    }

    std::string formatInt(int v) { 
        return std::to_string(v); 
    }

    std::string formatBool(bool v) { 
        return v ? "true" : "false"; 
    }

    std::string formatOptionalDouble(const std::optional<double>& v) {
        if (!v) {
            return "none";
        }
        return formatDouble(*v);
    }

    std::string formatColor(const Color& c) {
        return std::to_string(static_cast<int>(c.r)) + ", "
            + std::to_string(static_cast<int>(c.g)) + ", "
            + std::to_string(static_cast<int>(c.b));
    }

    std::string formatColorMode(ImageProcessor::ColorMode m) {
        switch (m) {
            case ImageProcessor::ColorMode::Red:   
                return "red";
            case ImageProcessor::ColorMode::Black: 
                return "black";
            case ImageProcessor::ColorMode::Dark:  
                return "dark";
            case ImageProcessor::ColorMode::Multi: 
                return "multi";
        }
        return "multi";
    }

    std::string formatOrderMode(ContourOrganizer::OrderMode m) {
        switch (m) {
            case ContourOrganizer::OrderMode::Reading: 
                return "reading";
            case ContourOrganizer::OrderMode::Nearest: 
                return "nearest";
        }
        return "reading";
    }

    // value map
    // section -> (key -> raw value), both lowercased.
    using ValueMap = std::map<std::string, std::map<std::string, std::string>>;

    bool parseFile(const std::string& path, ValueMap& values) {
        std::ifstream file(path);
        if (!file.is_open()) {
            return false;
        }

        std::string currentSection;
        std::string line;
        bool firstLine = true;

        while (std::getline(file, line)) {
            // Strip UTF-8 BOM on the very first line.
            if (firstLine &&
                line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
            firstLine = false;

            line = trim(line);
            if (line.empty()) {
                continue;
            }
            if (line[0] == '#' || line[0] == ';') {
                continue;
            }

            if (line.front() == '[' && line.back() == ']') {
                currentSection = toLower(trim(line.substr(1, line.size() - 2)));
                continue;
            }
            if (currentSection.empty()) {
                continue;  // key outside a section
            }

            const size_t eq = line.find('=');
            if (eq == std::string::npos) {
                continue;
            }

            std::string key = toLower(trim(line.substr(0, eq)));
            std::string value = trim(line.substr(eq + 1));
            values[currentSection][key] = value;
        }
        return true;
    }

    // Applies values from the map to a target config.
    // Unknown keys are silently ignored.
    struct Applier {
        const ValueMap& values;
        bool ok = true;

        const std::string* get(const std::string& section, const std::string& key) const {
            auto sit = values.find(section);
            if (sit == values.end()) {
                return nullptr;
            }
            auto kit = sit->second.find(key);
            if (kit == sit->second.end()) {
                return nullptr;
            }
            return &kit->second;
        }

        void boolValue(const std::string& s, const std::string& k, bool& out) {
            if (auto v = get(s, k)) { 
                if (!parseBool(*v, out)) 
                    ok = false; 
            }
        }
        void intValue(const std::string& s, const std::string& k, int& out) {
            if (auto v = get(s, k)) { 
                if (!parseInt(*v, out)) 
                    ok = false; 
            }
        }
        void doubleValue(const std::string& s, const std::string& k, double& out) {
            if (auto v = get(s, k)) { 
                if (!parseDouble(*v, out)) 
                    ok = false; 
            }
        }
        void optionalDouble(const std::string& s, const std::string& k, std::optional<double>& out) {
            if (auto v = get(s, k)) { 
                if (!parseOptionalDouble(*v, out)) 
                    ok = false; 
            }
        }
        void stringValue(const std::string& s, const std::string& k, std::string& out) {
            if (auto v = get(s, k)) { 
                out = *v; 
            }
        }
        void colorValue(const std::string& s, const std::string& k, Color& out) {
            if (auto v = get(s, k)) { 
                if (!parseColor(*v, out))
                    ok = false; 
            }
        }
        void colorMode(const std::string& s, const std::string& k, ImageProcessor::ColorMode& out) {
            if (auto v = get(s, k)) { 
                if (!parseColorMode(*v, out)) 
                    ok = false; 
            }
        }
        void orderMode(const std::string& s, const std::string& k, ContourOrganizer::OrderMode& out) {
            if (auto v = get(s, k)) { 
                if (!parseOrderMode(*v, out)) 
                    ok = false; 
            }
        }
    };

} // namespace

bool ConfigIO::load(const std::string& path, MotionCompiler::Config& config) {
    ValueMap values;
    if (!parseFile(path, values)) {
        return false;
    }

    Applier a{ values };

    // [image_processor]
    a.colorMode("image_processor", "color_mode", config.image.colorMode);
    a.intValue("image_processor", "black_threshold", config.image.blackThreshold);
    a.intValue("image_processor", "red_hue_low", config.image.redHueLow);
    a.intValue("image_processor", "red_hue_high", config.image.redHueHigh);
    a.boolValue("image_processor", "flip_y", config.image.flipY);
    a.doubleValue("image_processor", "origin_x", config.image.originX);
    a.doubleValue("image_processor", "origin_y", config.image.originY);
    a.intValue("image_processor", "upscale", config.image.upscale);
    a.intValue("image_processor", "max_upscaled_side", config.image.maxUpscaledSide);
    a.doubleValue("image_processor", "min_area_px2", config.image.minAreaPx2);
    a.doubleValue("image_processor", "min_area_mm2", config.image.minAreaMm2);
    a.boolValue("image_processor", "print_holes", config.image.printHoles);
    a.intValue("image_processor", "multi_spread_threshold", config.image.multiSpreadThreshold);
    a.intValue("image_processor", "multi_dark_threshold", config.image.multiDarkThreshold);
    a.intValue("image_processor", "color_sample_thickness", config.image.colorSampleThickness);
    a.doubleValue("image_processor", "color_weight_threshold", config.image.colorWeightThreshold);

    // [path_simplifier]
    a.doubleValue("path_simplifier", "rdp_epsilon_mm", config.path.rdpEpsilonMm);

    // [contour_organizer]
    a.orderMode("contour_organizer", "order_mode", config.organizer.order);
    a.doubleValue("contour_organizer", "fill_step_mm", config.organizer.fillStepMm);
    a.doubleValue("contour_organizer", "fill_min_line_mm", config.organizer.fillMinLineMm);
    a.doubleValue("contour_organizer", "skel_resolution_mm", config.organizer.skelResolutionMm);
    a.doubleValue("contour_organizer", "skel_simplify_mm", config.organizer.skelSimplifyMm);
    a.intValue("contour_organizer", "skel_max_raster_side", config.organizer.skelMaxRasterSide);
    a.doubleValue("contour_organizer", "skel_spur_ratio", config.organizer.skelSpurRatio);
    a.doubleValue("contour_organizer", "skel_junction_merge_ratio", config.organizer.skelJunctionMergeRatio);
    a.doubleValue("contour_organizer", "skel_max_retrace_mm", config.organizer.skelMaxRetraceMm);
    a.colorValue("contour_organizer", "color_perimeter", config.organizer.colorPerimeter);
    a.colorValue("contour_organizer", "color_skeleton", config.organizer.colorSkeleton);
    a.colorValue("contour_organizer", "color_fill", config.organizer.colorFill);
    a.intValue("contour_organizer", "color_tolerance", config.organizer.colorTolerance);
    a.intValue("contour_organizer", "color_min_chroma", config.organizer.colorMinChroma);
    a.boolValue("contour_organizer", "debug_log_color", config.organizer.debugLogColor);

    // [gcode]
    a.doubleValue("gcode", "feed_draw", config.gcode.feedDraw);
    a.doubleValue("gcode", "feed_travel", config.gcode.feedTravel);
    a.doubleValue("gcode", "z_up_angle", config.gcode.zUpAngle);
    a.doubleValue("gcode", "z_down_angle", config.gcode.zDownAngle);
    a.intValue("gcode", "z_up_dwell_ms", config.gcode.zUpDwellMs);
    a.intValue("gcode", "z_down_dwell_ms", config.gcode.zDownDwellMs);
    a.stringValue("gcode", "z_sync_cmd", config.gcode.zSyncCmd);
    a.stringValue("gcode", "z_sync_after_cmd", config.gcode.zSyncAfterCmd);
    a.intValue("gcode", "z_down_extra_ms", config.gcode.zDownExtraMs);
    a.optionalDouble("gcode", "z_feed", config.gcode.zFeed);
    a.doubleValue("gcode", "min_hop_mm", config.gcode.minHopMm);
    a.doubleValue("gcode", "width_mm", config.gcode.widthMm);
    a.doubleValue("gcode", "height_mm", config.gcode.heightMm);
    a.doubleValue("gcode", "rdp_epsilon_mm", config.gcode.rdpEpsilonMm);

    // [compiler]
    a.doubleValue("compiler", "scale", config.scale);
    a.optionalDouble("compiler", "output_width_mm", config.outputWidthMm);
    a.stringValue("compiler", "preview_path", config.previewPath);
    a.boolValue("compiler", "generate_preview", config.generatePreview);
    a.doubleValue("compiler", "preview_ppm", config.previewPpm);
    a.intValue("compiler", "preview_margin_px", config.previewMarginPx);
    a.intValue("compiler", "preview_line_width", config.previewLineWidth);
    a.intValue("compiler", "preview_point_radius", config.previewPointRadius);

    return a.ok;
}

bool ConfigIO::save(const std::string& path, const MotionCompiler::Config& config) {
    std::ofstream file(path, std::ios::out | std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }

    auto section = [&](const char* name) {
        file << "\n[" << name << "]\n";
    };

    auto kv = [&](const char* k, const std::string& v) {
        file << k << " = " << v << "\n";
    };

    // [image_processor]
    section("image_processor");
    kv("color_mode", formatColorMode(config.image.colorMode));
    kv("black_threshold", formatInt(config.image.blackThreshold));
    kv("red_hue_low", formatInt(config.image.redHueLow));
    kv("red_hue_high", formatInt(config.image.redHueHigh));
    kv("flip_y", formatBool(config.image.flipY));
    kv("origin_x", formatDouble(config.image.originX));
    kv("origin_y", formatDouble(config.image.originY));
    kv("upscale", formatInt(config.image.upscale));
    kv("max_upscaled_side", formatInt(config.image.maxUpscaledSide));
    kv("min_area_px2", formatDouble(config.image.minAreaPx2));
    kv("min_area_mm2", formatDouble(config.image.minAreaMm2));
    kv("print_holes", formatBool(config.image.printHoles));
    kv("multi_spread_threshold", formatInt(config.image.multiSpreadThreshold));
    kv("multi_dark_threshold", formatInt(config.image.multiDarkThreshold));
    kv("color_sample_thickness", formatInt(config.image.colorSampleThickness));
    kv("color_weight_threshold", formatDouble(config.image.colorWeightThreshold));

    // [path_simplifier]
    section("path_simplifier");
    kv("rdp_epsilon_mm", formatDouble(config.path.rdpEpsilonMm));

    // [contour_organizer]
    section("contour_organizer");
    kv("order_mode", formatOrderMode(config.organizer.order));
    kv("fill_step_mm", formatDouble(config.organizer.fillStepMm));
    kv("fill_min_line_mm", formatDouble(config.organizer.fillMinLineMm));
    kv("skel_resolution_mm", formatDouble(config.organizer.skelResolutionMm));
    kv("skel_simplify_mm", formatDouble(config.organizer.skelSimplifyMm));
    kv("skel_max_raster_side", formatInt(config.organizer.skelMaxRasterSide));
    kv("skel_spur_ratio", formatDouble(config.organizer.skelSpurRatio));
    kv("skel_junction_merge_ratio", formatDouble(config.organizer.skelJunctionMergeRatio));
    kv("skel_max_retrace_mm", formatDouble(config.organizer.skelMaxRetraceMm));
    kv("color_perimeter", formatColor(config.organizer.colorPerimeter));
    kv("color_skeleton", formatColor(config.organizer.colorSkeleton));
    kv("color_fill", formatColor(config.organizer.colorFill));
    kv("color_tolerance", formatInt(config.organizer.colorTolerance));
    kv("color_min_chroma", formatInt(config.organizer.colorMinChroma));
    kv("debug_log_color", formatBool(config.organizer.debugLogColor));

    // [gcode]
    section("gcode");
    kv("feed_draw", formatDouble(config.gcode.feedDraw));
    kv("feed_travel", formatDouble(config.gcode.feedTravel));
    kv("z_up_angle", formatDouble(config.gcode.zUpAngle));
    kv("z_down_angle", formatDouble(config.gcode.zDownAngle));
    kv("z_up_dwell_ms", formatInt(config.gcode.zUpDwellMs));
    kv("z_down_dwell_ms", formatInt(config.gcode.zDownDwellMs));
    kv("z_sync_cmd", config.gcode.zSyncCmd);
    kv("z_sync_after_cmd", config.gcode.zSyncAfterCmd);
    kv("z_down_extra_ms", formatInt(config.gcode.zDownExtraMs));
    kv("z_feed", formatOptionalDouble(config.gcode.zFeed));
    kv("min_hop_mm", formatDouble(config.gcode.minHopMm));
    kv("width_mm", formatDouble(config.gcode.widthMm));
    kv("height_mm", formatDouble(config.gcode.heightMm));
    kv("rdp_epsilon_mm", formatDouble(config.gcode.rdpEpsilonMm));

    // [compiler]
    section("compiler");
    kv("scale", formatDouble(config.scale));
    kv("output_width_mm", formatOptionalDouble(config.outputWidthMm));
    kv("preview_path", config.previewPath);
    kv("generate_preview", formatBool(config.generatePreview));
    kv("preview_ppm", formatDouble(config.previewPpm));
    kv("preview_margin_px", formatInt(config.previewMarginPx));
    kv("preview_line_width", formatInt(config.previewLineWidth));
    kv("preview_point_radius", formatInt(config.previewPointRadius));

    return file.good();
}
