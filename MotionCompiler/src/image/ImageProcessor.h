#pragma once

#include "../model/ImageProfile.h"

#include <opencv2/core.hpp>

#include <string>

class ImageProcessor {
public:
    enum class ColorMode {
        Red,     // только красные пиксели (старое поведение)
        Black,   // только ЂчЄрныеї (по max каналу)
        Dark,    // тЄмные (по €ркости)
        Multi    // все не-белые пиксели Ч дл€ цветного режима
    };

    struct Config {
        //  акие пиксели считать Ђрисункомї.
        // Multi Ч используетс€ по умолчанию, чтобы каждый контур
        // получил свой цвет и был обработан по цвету.
        ColorMode colorMode = ColorMode::Multi;
        int blackThreshold = 128;
        int redHueLow = 10;
        int redHueHigh = 160;

        // “рансформаци€ пиксель -> мм
        bool flipY = true;
        double originX = 6.0;
        double originY = 6.0;

        // »звлечение контуров
        int upscale = 8;
        int maxUpscaledSide = 6000;
        double minAreaPx2 = 0.1;
        double minAreaMm2 = 0.1;
        bool printHoles = true;
    };

    explicit ImageProcessor(Config config = {});

    // «агружает и нормализует в CV_8UC3 BGR.
    bool loadImage(const std::string& filename, cv::Mat& image) const;

    // —троит Ђполе рисовани€ї в [0,1], CV_32F.
    cv::Mat buildField(const cv::Mat& image) const;

    // colorImage (BGR) Ч исходное изображение дл€ вычислени€ среднего
    // цвета каждого контура. ≈сли пусто Ч color останетс€ {0,0,0}.
    ImageProfile extractContours(const cv::Mat& field,
        const cv::Mat& colorImage,
        double scale) const;

private:
    Config config;
};
