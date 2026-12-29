#pragma once

#include "../model/ImageProfile.h"

#include <opencv2/core.hpp>

#include <string>

class ImageProcessor {
public:
    enum class ColorMode {
        Red,     // только красные пиксели (старое поведение)
        Black,   // только «чёрные» (по max каналу)
        Dark,    // тёмные (по яркости)
        Multi    // все не-белые пиксели — для цветного режима
    };

    struct Config {
        // Какие пиксели считать «рисунком».
        // Multi — используется по умолчанию, чтобы каждый контур
        // получил свой цвет и был обработан по цвету.
        ColorMode colorMode = ColorMode::Multi;
        int blackThreshold = 128;
        int redHueLow = 10;
        int redHueHigh = 160;

        // Трансформация пиксель -> мм
        bool flipY = true;
        double originX = 6.0;
        double originY = 6.0;

        // Извлечение контуров
        int upscale = 8;
        int maxUpscaledSide = 6000;
        double minAreaPx2 = 0.1;
        double minAreaMm2 = 0.1;
        bool printHoles = true;

        // --- Multi-режим: пороги «цветности» и «тёмности» ---
        // spread = max(R,G,B) - min(R,G,B)
        // spread > multiSpreadThreshold  -> пиксель «цветной»
        // max(R,G,B) < multiDarkThreshold -> пиксель «тёмный»
        int multiSpreadThreshold = 30;
        int multiDarkThreshold = 200;

        // --- Семплинг цвета контура ---
        // Толщина полосы вдоль контура, по которой усредняется цвет.
        int colorSampleThickness = 3;
        // Пиксели с «чернильностью» (field) ниже порога игнорируются.
        double colorWeightThreshold = 0.3;
    };

    explicit ImageProcessor(Config config = {});

    // Загружает и нормализует в CV_8UC3 BGR.
    bool loadImage(const std::string& filename, cv::Mat& image) const;

    // Строит «поле рисования» в [0,1], CV_32F.
    cv::Mat buildField(const cv::Mat& image) const;

    // colorImage (BGR) — исходное изображение для вычисления среднего
    // цвета каждого контура. Если пусто — color останется {0,0,0}.
    ImageProfile extractContours(const cv::Mat& field,
        const cv::Mat& colorImage,
        double scale) const;

private:
    Config config;
};
