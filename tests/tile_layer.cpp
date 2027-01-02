// Run from the repository root after engine/compile.sh creates its stub config.
// c++ -std=c++17 tests/tile_layer.cpp -o /tmp/tile_layer && /tmp/tile_layer
#include "../engine/tile_layer.hpp"
#include <assert.h>

static constexpr int width = 13, height = 9;
static uint16_t screen[height][width];
static int calls;
Draw::Draw() = default;
Draw::~Draw() = default;
Vector Draw::getDisplaySize() const noexcept { return Vector(width, height); }

template <typename Pixel>
static void blit(int x, int y, const Pixel *src, int w, int h)
{
    assert(w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= width && y + h <= height);
    ++calls;
    for (int v = 0; v < h; ++v)
        for (int u = 0; u < w; ++u)
            screen[y + v][x + u] = *src++;
}

void Draw::image(uint16_t x, uint16_t y, const uint8_t *p, uint16_t w, uint16_t h) { blit(x, y, p, w, h); }
void Draw::image(uint16_t x, uint16_t y, const uint16_t *p, uint16_t w, uint16_t h) { blit(x, y, p, w, h); }

template <typename Pixel>
static void checkScroll(Draw &draw)
{
    const uint8_t ids[] = {1, 0, 8, 9, 127, 128, 254, 255, 3, 5, 6, 7};
    const TileLayer layer(ids, sizeof(ids), 4, 3, 4);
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
                    assert(screen[v][u] == (id ? tiles[(id - 1) * 16 + sy % 4 * 4 + sx % 4] : 0xffff));
                }
        }
}

int main()
{
    Draw draw;
    checkScroll<uint8_t>(draw);
    checkScroll<uint16_t>(draw);

    // A fully visible tile is a single blit, including a tile whose
    // pixels are all zero. Empty cells and incomplete tiles leave it alone.
    const uint8_t ids[] = {1, 0, 2};
    const uint16_t bank[] = {0, 0, 0, 0, 1, 2, 3};
    TileLayer row(ids, sizeof(ids), 3, 1, 2);
    screen[0][0] = screen[0][2] = screen[0][4] = 123;
    calls = 0;
    row.render(draw, bank, 7);
    assert(calls == 1 && screen[0][0] == 0 && screen[0][2] == 123 && screen[0][4] == 123);

    uint8_t cells[256];
    for (int i = 0; i < 256; ++i)
        cells[i] = (uint8_t)i;
    TileLayer layer(cells, sizeof(cells), 16, 16, 1);
    for (int i = 0; i < 256; ++i)
        assert(layer.tileAt(i % 16, i / 16) == i);
    assert(!layer.tileAt(16, 0) && !layer.tileAt(0, 16));
    calls = 0;
    layer.render(draw, cells, 255, -15, -15);
    assert(calls == 1 && screen[0][0] == 254);

    calls = 0;
    layer.render(draw, cells, 254, -15, -15);
    layer.render(draw, cells, 255, INT32_MIN, INT32_MAX);
    layer.render(draw, cells, 255, INT32_MAX, INT32_MIN);
    TileLayer(cells, 256, 0, 16, 1).render(draw, cells, 255);
    TileLayer(cells, 255, 16, 16, 1).render(draw, cells, 255);
    TileLayer(cells, 256, 16, 16, 0).render(draw, cells, 255);
    TileLayer(nullptr, 256, 16, 16, 1).render(draw, cells, 255);
    assert(calls == 0);
}
