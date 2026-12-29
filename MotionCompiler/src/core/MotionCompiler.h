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

        // Масштаб (мм на пиксель). Если задан outputWidthMm — scale вычисляется.
        double scale = 2.0;
        std::optional<double> outputWidthMm;

        // Превью
        std::string previewPath = "preview.png";
        bool generatePreview = true;
        double previewPpm = 4.0;       // пикселей на мм
        int previewMarginPx = 20;      // поля, px
        int previewLineWidth = 2;      // толщина линии контура, px
        int previewPointRadius = 2;    // радиус точки-вершины, px
    };

    MotionCompiler();
    explicit MotionCompiler(Config config);
    ~MotionCompiler();

    // Полный конвейер: image -> field -> contours -> RDP -> order -> gcode.
    // При успехе (и при generatePreview) пишет PNG-превью.
    bool compileImageProfiles(const std::string& inputImage,
        const std::string& outputGcode) const;

    // Оставлено как заглушка для совместимости с C API.
    bool compileCode(const std::string& inputFilename,
        const std::string& outputFilename) const;

    // --- I/O настроек ---
    // Загружает настройки из INI-подобного файла в `this->config`.
    // Неизвестные секции/ключи игнорируются, отсутствующие — сохраняют
    // текущие значения. Возвращает false при ошибке открытия/парсинга.
    bool loadConfig(const std::string& path);

    // Сохраняет текущий `this->config` в INI-подобный файл.
    bool saveConfig(const std::string& path) const;

private:
    Config config;
};
