// Run from the repository root after engine/compile.sh creates its stub config.
// c++ -std=c++17 tests/tile_layer.cpp -o /tmp/tile_layer && /tmp/tile_layer
#include "../engine/tile_layer.hpp"
#include <stdio.h>
#include <stdlib.h>

// Keep checking bounds and pixels in release builds too.
static void check(bool passed, int line)
{
    if (!passed)
    {
        fprintf(stderr, "Tile layer check failed at line %d\n", line);
        abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

static constexpr int width = 13, height = 9;
static int displayWidth = width;
static uint16_t screen[height][320];
static int calls;
static const void *expectedSource;
Draw::Draw() = default;
Draw::~Draw() = default;
Vector Draw::getDisplaySize() const noexcept { return Vector(displayWidth, height); }

template <typename Pixel>
static void blit(int x, int y, const Pixel *src, int w, int h)
{
    CHECK(w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= displayWidth && y + h <= height);
    if (expectedSource)
        CHECK(src == expectedSource);
    ++calls;
    for (int v = 0; v < h; ++v)
        for (int u = 0; u < w; ++u)
            screen[y + v][x + u] = *src++;
}

void Draw::image(uint16_t x, uint16_t y, const uint8_t *p, uint16_t w, uint16_t h) { blit(x, y, p, w, h); }
void Draw::image(uint16_t x, uint16_t y, const uint16_t *p, uint16_t w, uint16_t h) { blit(x, y, p, w, h); }

template <typename Pixel>
static void checkScroll(Draw &draw, TileLayer::BlitMode mode)
{
    const uint8_t ids[] = {1, 0, 8, 9, 127, 128, 254, 255, 3, 5, 6, 7};
    const TileLayer layer(ids, sizeof(ids), 4, 3, 4, mode);
    Pixel tiles[255 * 16];
    for (int i = 0; i < 255 * 16; ++i)
        tiles[i] = (Pixel)(i * 13 + 1);

    // Compare the clipped blits against a pixel-by-pixel reference.
    for (int y = -13; y <= height; ++y)
        for (int x = -17; x <= width; ++x)
        {
            for (auto &row : screen)
                for (auto &pixel : row)
                    pixel = 0xffff;
            layer.render(draw, tiles, 255 * 16, x, y);
            for (int v = 0; v < height; ++v)
                for (int u = 0; u < width; ++u)
                {
                    int sx = u - x, sy = v - y;
                    int id = sx < 0 || sx >= 16 || sy < 0 || sy >= 12 ? 0 : ids[sy / 4 * 4 + sx / 4];
                    CHECK(screen[v][u] == (id ? tiles[(id - 1) * 16 + sy % 4 * 4 + sx % 4] : 0xffff));
                }
        }
}

template <typename Pixel>
static void checkRegions(Draw &draw, TileLayer::BlitMode mode)
{
    const uint8_t cells[] = {1, 0, 2, 3, 1, 2, 1, 2};
    const TileLayer layer(cells, sizeof(cells), 4, 2, 4, mode);
    Pixel bank[32];
    for (int i = 0; i < 32; ++i)
        bank[i] = (Pixel)(i % 5);
    // The dirty region clips against all four display edges. Empty cells,
    // a missing tile (3) and matching pixels must preserve the frame below.
    const TileLayer::Region areas[] = {{0, 0, width, height}, {2, 1, 7, 5}, {11, 6, 8, 8},
                                       {4, 4, 0, 2}, {UINT16_MAX, UINT16_MAX, 8, 8}};
    for (auto area : areas)
        for (int x = -16; x <= width; ++x)
            for (int y = -8; y <= height; ++y)
            {
                for (auto &row : screen)
                    for (auto &pixel : row)
                        pixel = 99;
                calls = 0;
                layer.renderRegion(draw, bank, 32, area, x, y, 2);
                bool painted = false;
                for (int v = 0; v < height; ++v)
                    for (int u = 0; u < width; ++u)
                    {
                        const int sx = u - x, sy = v - y;
                        int expected = 99;
                        if (u >= area.x && u < area.x + area.width && v >= area.y && v < area.y + area.height &&
                            sx >= 0 && sx < 16 && sy >= 0 && sy < 8)
                        {
                            const int id = cells[sy / 4 * 4 + sx / 4];
                            if (id == 1 || id == 2)
                            {
                                const int color = bank[(id - 1) * 16 + sy % 4 * 4 + sx % 4];
                                if (color != 2)
                                    expected = color;
                            }
                        }
                        painted |= expected != 99;
                        CHECK(screen[v][u] == expected);
                    }
                CHECK(painted == (calls > 0));
            }
}

template <typename Pixel>
static void checkBatching(Draw &draw)
{
    displayWidth = 320;
    uint8_t cells[41];
    Pixel bank[64];
    for (auto &id : cells)
        id = 1;
    for (int i = 0; i < 64; ++i)
        bank[i] = (Pixel)(i + 1);
    TileLayer layer(cells, sizeof(cells), 41, 1, 8);
    calls = 0;
    layer.render(draw, bank, 64, -1, 0);
    CHECK(calls == 3 * 8);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < displayWidth; ++x)
            CHECK(screen[y][x] == bank[y * 8 + (x + 1) % 8]);

    // Repaint only the old actor bounds, crossing a tile boundary.
    for (int x = 0; x < displayWidth; ++x)
        screen[2][x] = 99;
    calls = 0;
    layer.renderRegion(draw, bank, 64, {117, 2, 7, 1}, -1, 0);
    CHECK(calls == 1);
    for (int x = 0; x < displayWidth; ++x)
        CHECK(screen[2][x] == (x >= 117 && x < 124 ? bank[16 + (x + 1) % 8] : 99));

    // The color key is optional. Black can still be drawn as a solid pixel.
    const Pixel zeros[64] = {};
    calls = 0;
    layer.render(draw, zeros, 64, 0, 0, 0);
    CHECK(calls == 0 && screen[2][0] == 99);
    layer.render(draw, zeros, 64);
    CHECK(calls == 24 && screen[2][0] == 0);

    // A clipped tile may span several batches. Exercise a key next to
    // the first batch boundary and a crop into the second tile.
    static Pixel wide[127 * 127];
    for (int x = 0; x < 127; ++x)
        wide[x] = (Pixel)(x + 1);
    TileLayer large(cells, sizeof(cells), 3, 1, 127);
    for (int x = 0; x < displayWidth; ++x)
        screen[0][x] = 999;
    large.renderRegion(draw, wide, 127 * 127, {0, 0, 320, 1}, -3, 0, 124);
    for (int x = 0; x < displayWidth; ++x)
    {
        const int color = (x + 3) % 127 + 1;
        CHECK(screen[0][x] == (color == 124 ? 999 : color));
    }
    displayWidth = width;
}

template <typename Pixel>
static void checkDirect(Draw &draw)
{
    const uint8_t cells[] = {1, 1, 0};
    const Pixel bank[] = {1, 2, 3, 4, 0, 5, 6, 0, 7, 8, 9, 10, 11, 12, 13, 14};
    TileLayer layer(cells, sizeof(cells), 3, 1, 4, TileLayer::BlitMode::Direct);

    // Adjacent intact tiles should reuse the same bank address without packing.
    calls = 0;
    expectedSource = bank;
    layer.render(draw, bank, 16);
    CHECK(calls == 2);
    calls = 0;
    expectedSource = bank + 5;
    layer.renderRegion(draw, bank, 16, {1, 1, 2, 1});
    CHECK(calls == 1);
    calls = 0;
    layer.renderRegion(draw, bank, 16, {0, 1, 8, 1}, 0, 0, 0);
    CHECK(calls == 2);
    expectedSource = nullptr;
}

int main()
{
    Draw draw;
    const TileLayer::BlitMode modes[] = {TileLayer::BlitMode::Batched, TileLayer::BlitMode::Direct};
    for (auto mode : modes)
    {
        checkScroll<uint8_t>(draw, mode);
        checkScroll<uint16_t>(draw, mode);
        checkRegions<uint8_t>(draw, mode);
        checkRegions<uint16_t>(draw, mode);
    }
    checkDirect<uint8_t>(draw);
    checkDirect<uint16_t>(draw);
    checkBatching<uint8_t>(draw);
    checkBatching<uint16_t>(draw);

    // A fully visible tile is a single blit, including a tile whose
    // pixels are all zero. Empty cells and incomplete tiles leave it alone.
    const uint8_t ids[] = {1, 0, 2};
    const uint16_t bank[] = {0, 0, 0, 0, 1, 2, 3};
    TileLayer row(ids, sizeof(ids), 3, 1, 2);
    screen[0][0] = screen[0][2] = screen[0][4] = 123;
    calls = 0;
    row.render(draw, bank, 7);
    CHECK(calls == 1 && screen[0][0] == 0 && screen[0][2] == 123 && screen[0][4] == 123);

    uint8_t cells[256];
    for (int i = 0; i < 256; ++i)
        cells[i] = (uint8_t)i;
    TileLayer layer(cells, sizeof(cells), 16, 16, 1);
    for (int i = 0; i < 256; ++i)
        CHECK(layer.tileAt(i % 16, i / 16) == i);
    CHECK(!layer.tileAt(16, 0) && !layer.tileAt(0, 16));
    calls = 0;
    layer.render(draw, cells, 255, -15, -15);
    CHECK(calls == 1 && screen[0][0] == 254);

    calls = 0;
    layer.render(draw, cells, 254, -15, -15);
    layer.render(draw, cells, 255, INT32_MIN, INT32_MAX);
    layer.render(draw, cells, 255, INT32_MAX, INT32_MIN);
    TileLayer(cells, 256, 0, 16, 1).render(draw, cells, 255);
    TileLayer(cells, 255, 16, 16, 1).render(draw, cells, 255);
    TileLayer(cells, 256, 16, 16, 0).render(draw, cells, 255);
    TileLayer(nullptr, 256, 16, 16, 1).render(draw, cells, 255);
    CHECK(calls == 0);
}
