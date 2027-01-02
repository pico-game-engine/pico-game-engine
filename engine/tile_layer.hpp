#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "draw.hpp"

// Non-owning, row-major map. Zero leaves the destination unchanged.
class TileLayer
{
public:
    // Direct passes slices of the tile bank to cheap memory blitters.
    // Batched reduces calls to display drivers with high transfer overhead.
    enum class BlitMode : uint8_t { Batched, Direct };

private:
    const uint8_t *cells;
    uint16_t columns;
    uint16_t rows;
    uint8_t tileSize;
    BlitMode mode;

public:
    TileLayer(const uint8_t *cells, size_t cellCount, uint16_t columns, uint16_t rows, uint8_t tileSize,
              BlitMode mode = BlitMode::Batched)
        : cells(cells), columns(columns), rows(rows), tileSize(tileSize), mode(mode)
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

    struct Region
    {
        uint16_t x, y, width, height; // Display pixels, independent of the layer offset.
    };

    // Packed square tiles, starting with ID 1. Count pixels, not bytes.
    // The optional key is compared before any display color conversion.
    template <typename Pixel>
    void render(Draw &draw, const Pixel *tiles, size_t pixelCount,
                int32_t x = 0, int32_t y = 0, int32_t transparent = -1) const
    {
        renderRegion(draw, tiles, pixelCount, {0, 0, UINT16_MAX, UINT16_MAX}, x, y, transparent);
    }

    // Only the caller knows which parts of a shared framebuffer are intact.
    // An empty dirty rectangle does no work, even if the layer has moved.
    template <typename Pixel>
    void renderRegion(Draw &draw, const Pixel *tiles, size_t pixelCount, Region region,
                      int32_t x = 0, int32_t y = 0, int32_t transparent = -1) const
    {
        if (!cells || !tiles || !region.width || !region.height)
            return;
        const Vector screen = draw.getDisplaySize();
        const int32_t left = region.x, top = region.y;
        const int32_t right = smaller((int32_t)screen.x, left + region.width);
        const int32_t bottom = smaller((int32_t)screen.y, top + region.height);
        const int32_t size = tileSize;
        // Reject extreme offsets before subtracting them from screen coordinates.
        if (left >= right || top >= bottom || x >= right || y >= bottom ||
            x <= left - size * columns || y <= top - size * rows)
            return;

        const size_t area = (size_t)size * size;
        const size_t tileCount = pixelCount / area;
        if (!tileCount)
            return;
        const int32_t first = x < left ? (left - x) / size : 0;
        const int32_t end = smaller(columns, (right - x + size - 1) / size);
        const int32_t firstRow = y < top ? (top - y) / size : 0;
        y += firstRow * size;
        for (int32_t row = firstRow; row < rows && y < bottom; ++row, y += size)
        {
            const uint8_t *line = cells + (size_t)row * columns;
            const int32_t sy = y < top ? top - y : 0;
            const int32_t stop = smaller(size, bottom - y);
            int32_t col = first;
            while (col < end)
            {
                if (!line[col] || line[col] > tileCount)
                {
                    ++col;
                    continue;
                }
                // Never batch across a hole in the map.
                const int32_t start = col++;
                if (mode == BlitMode::Batched)
                {
                    while (col < end && line[col] && line[col] <= tileCount)
                        ++col;
                }
                const int32_t dst = x + start * size;
                const int32_t skip = dst < left ? left - dst : 0;
                const int32_t width = smaller(x + col * size, right) - dst - skip;
                if (transparent < 0 && width == size && !skip)
                {
                    // A single, horizontally intact tile is already packed.
                    const Pixel *src = tiles + (line[start] - 1) * area + sy * size;
                    draw.image(dst, y + sy, src, size, stop - sy);
                    continue;
                }
                if (mode == BlitMode::Direct)
                {
                    const Pixel *src = tiles + (line[start] - 1) * area + skip;
                    for (int32_t i = sy; i < stop; ++i)
                        drawSpans(draw, src + i * size, width, dst + skip, y + i, transparent);
                    continue;
                }
                for (int32_t i = sy; i < stop; ++i)
                    drawRow(draw, tiles + i * size, line + start, size, skip, width,
                            dst + skip, y + i, transparent);
            }
        }
    }

private:
    static int32_t smaller(int32_t a, int32_t b) { return a < b ? a : b; }

    // Draw has no source stride. For cropped or keyed tiles, pass visible
    // spans of the original bank directly to the blitter.
    template <typename Pixel>
    static void drawSpans(Draw &draw, const Pixel *src, int32_t width,
                          int32_t x, int32_t y, int32_t transparent)
    {
        if (transparent < 0)
        {
            draw.image(x, y, src, width, 1);
            return;
        }
        int32_t i = 0;
        while (i < width)
        {
            while (i < width && src[i] == transparent)
                ++i;
            const int32_t start = i;
            while (i < width && src[i] != transparent)
                ++i;
            if (start < i)
                draw.image(x + start, y, src + start, i - start, 1);
        }
    }

    template <typename Pixel>
    static void drawRow(Draw &draw, const Pixel *tiles, const uint8_t *ids, int32_t size,
                        int32_t skip, int32_t width, int32_t x, int32_t y, int32_t transparent)
    {
        // Bound stack use even on wide displays. A full batch fits one
        // PicoCalc RGB332 framebuffer transfer after driver conversion.
        constexpr int32_t capacity = 120;
        Pixel pixels[capacity];
        int32_t used = 0;
        const auto flush = [&]() {
            if (used)
                draw.image(x - used, y, pixels, used, 1);
            used = 0;
        };

        while (width > 0)
        {
            const Pixel *src = tiles + (*ids - 1) * size * size + skip;
            const int32_t count = smaller(smaller(size - skip, width), capacity - used);
            if (transparent < 0)
            {
                memcpy(pixels + used, src, count * sizeof(Pixel));
                used += count;
                x += count;
            }
            else
            {
                for (int32_t i = 0; i < count; ++i, ++x)
                {
                    if (src[i] == transparent)
                        flush();
                    else
                        pixels[used++] = src[i];
                }
            }
            if (used == capacity)
                flush();
            width -= count;
            skip += count;
            if (skip == size)
            {
                ++ids;
                skip = 0;
            }
        }
        flush();
    }
};
