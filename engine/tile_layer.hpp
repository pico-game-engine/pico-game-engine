#pragma once
#include <stddef.h>
#include <stdint.h>
#include "draw.hpp"

// Non-owning, row-major map. Zero leaves the destination unchanged.
class TileLayer
{
private:
    const uint8_t *cells;
    uint16_t columns;
    uint16_t rows;
    uint8_t tileSize;

public:
    TileLayer(const uint8_t *cells, size_t cellCount, uint16_t columns, uint16_t rows, uint8_t tileSize)
        : cells(cells), columns(columns), rows(rows), tileSize(tileSize)
    {
        if (!columns || !rows || !tileSize || cellCount / columns < rows)
            this->cells = nullptr;
    }

    uint8_t tileAt(uint16_t column, uint16_t row) const noexcept
    {
        if (!cells || column >= columns || row >= rows)
            return 0;
        return cells[(size_t)row * columns + column];
    }

    // Packed square tiles, starting with ID 1. pixelCount counts pixels,
    // not bytes. The two Draw::image overloads accept uint8_t and uint16_t.
    template <typename Pixel>
    void render(Draw &draw, const Pixel *tiles, size_t pixelCount, int32_t x = 0, int32_t y = 0) const
    {
        if (!cells || !tiles)
            return;
        const Vector screen = draw.getDisplaySize();
        const int32_t width = (int32_t)screen.x;
        const int32_t height = (int32_t)screen.y;
        const int32_t size = tileSize;
        if (x >= width || y >= height || x <= -size * columns || y <= -size * rows)
            return;

        const size_t area = (size_t)size * size;
        const size_t tileCount = pixelCount / area;
        // Skip hidden rows and columns before walking the visible rectangle.
        const int32_t firstColumn = x < 0 ? -x / size : 0;
        const int32_t firstRow = y < 0 ? -y / size : 0;
        x += firstColumn * size;
        y += firstRow * size;
        for (int32_t row = firstRow; row < rows && y < height; ++row, y += size)
        {
            const uint8_t *line = cells + (size_t)row * columns;
            const int32_t top = y < 0 ? -y : 0;
            const int32_t bottom = y + size > height ? height - y : size;
            int32_t dstX = x;
            for (int32_t col = firstColumn; col < columns && dstX < width; ++col, dstX += size)
            {
                const uint8_t id = line[col];
                if (!id || id > tileCount)
                    continue;
                const Pixel *src = tiles + (id - 1) * area + top * size;
                if (dstX >= 0 && dstX + size <= width)
                {
                    draw.image(dstX, y + top, src, size, bottom - top);
                    continue;
                }

                // The driver accepts packed rectangles with no source stride.
                // Only tiles cut by the left or right edge need row blits.
                const int32_t left = dstX < 0 ? -dstX : 0;
                const int32_t right = dstX + size > width ? width - dstX : size;
                for (int32_t i = top; i < bottom; ++i, src += size)
                    draw.image(dstX + left, y + i, src + left, right - left, 1);
            }
        }
    }
};
