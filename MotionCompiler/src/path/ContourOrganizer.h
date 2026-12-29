#pragma once

#include "../model/ImageProfile.h"

#include <vector>

class ContourOrganizer {
public:
    enum class OrderMode { Reading, Nearest };

    struct Config {
        OrderMode order = OrderMode::Reading;

        // Шаг заполнения (мм).
        double fillStepMm = 3.0;

        // Минимальная длина сегмента заливки (мм) — микро-сегменты
        // короче этого отбрасываются.
        double fillMinLineMm = 0.001;

        // --- Скелетизация ---
        double skelResolutionMm = 0.0;     // 0 = авто (по толщине линии)
        double skelSimplifyMm = 0.05;
        int skelMaxRasterSide = 1024;

        // Чистка скелета, в долях толщины линии (см. SkeletonConfig).
        double skelSpurRatio = 1.0;
        double skelJunctionMergeRatio = 1.0;

        // Максимальная длина повторного прохода по уже нарисованному (мм).
        // Больше → меньше подъёмов пера, но хуже качество (двойные линии).
        // 0 = никогда не проходить повторно (всегда поднимать перо).
        double skelMaxRetraceMm = 2.0;

        // --- Классификация цвета ---
        // Цветовые якоря.
        Color colorPerimeter{ 0,   0,   0 };
        Color colorSkeleton{ 255, 0,   0 };
        Color colorFill{ 0,   0,   255 };

        // Допуск до якоря (евклидово расстояние в RGB, 0..441).
        // Больше → «прощает» антиалиасинг и JPEG-шум.
        // Если ни один якорь не в пределах допуска — включается
        // классификация по тону (доминирующему каналу).
        int colorTolerance = 80;

        // Минимальная «насыщенность» (max-min канала), чтобы считать
        // цвет цветным. Ниже порога → серый/чёрный → Perimeter.
        int colorMinChroma = 30;

        // Отладка: печатать в stderr цвет и выбранный режим
        // для каждого корневого контура.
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
