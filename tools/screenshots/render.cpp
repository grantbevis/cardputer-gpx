#include "display_ui.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>

#define PROGMEM
#include <glcdfont.h>
#undef PROGMEM

// Headless subset of the M5Canvas API used by display_ui.h.
class Canvas {
    std::array<uint16_t, 240 * 135> pixels{};
    int x = 0, y = 0, scale = 1;
    uint16_t ink = 0;

    void pixel(int px, int py, uint16_t color) {
        if (px < 0 || py < 0 || px >= 240 || py >= 135)
            throw std::out_of_range("drawing outside the LCD");
        pixels[240 * py + px] = color;
    }

    static bool inside(int i, int j, int w, int h, int r) {
        if (i < 0 || j < 0 || i >= w || j >= h) return false;
        const int dx = std::max(0, r - std::min(i, w - 1 - i));
        const int dy = std::max(0, r - std::min(j, h - 1 - j));
        return dx * dx + dy * dy <= r * (r + 1);
    }

public:
    void setTextWrap(bool) {}
    void setTextSize(int size) { scale = size; }
    void setTextColor(uint16_t color) { ink = color; }
    void setCursor(int px, int py) { x = px; y = py; }
    void fillScreen(uint16_t color) { pixels.fill(color); }

    void fillRect(int px, int py, int w, int h, uint16_t color) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) pixel(px + i, py + j, color);
    }
    void drawFastVLine(int px, int py, int h, uint16_t color) {
        fillRect(px, py, 1, h, color);
    }
    void fillRoundRect(int px, int py, int w, int h, int r, uint16_t color) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                if (inside(i, j, w, h, r)) pixel(px + i, py + j, color);
    }
    void drawRoundRect(int px, int py, int w, int h, int r, uint16_t color) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                if (inside(i, j, w, h, r) && !inside(i-1, j-1, w-2, h-2, r-1))
                    pixel(px + i, py + j, color);
    }
    void fillCircle(int px, int py, int r, uint16_t color) {
        fillRoundRect(px-r, py-r, 2*r+1, 2*r+1, r, color);
    }
    void print(const char* str) {
        while (*str) {
            const auto c = static_cast<unsigned char>(*str++);
            for (int i = 0; i < 5; ++i)
                for (int j = 0; j < 8; ++j)
                    if (font[c * 5 + i] & (1 << j))
                        fillRect(x + i * scale, y + j * scale, scale, scale, ink);
            x += 6 * scale;
        }
    }
    template<class... Args> void printf(const char* fmt, Args... args) {
        char buf[128];
        int n = std::snprintf(buf, sizeof(buf), fmt, args...);
        if (n < 0 || n >= int(sizeof(buf))) throw std::runtime_error("format error");
        print(buf);
    }
    void save(const std::string& name) const {
        std::ofstream out(name + ".rgb", std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        for (auto c : pixels) {
            out.put((c >> 11) * 255 / 31);
            out.put(((c >> 5) & 63) * 255 / 63);
            out.put((c & 31) * 255 / 31);
        }
        out.close();
    }
};

int main() {
    Canvas canvas;
    std::string name, file, draft;
    ui::View view{name, file, draft};
    auto save = [&](const char* scene) {
        ui::Renderer<Canvas>{canvas, view}.draw();
        canvas.save(scene);
    };
    save("searching");
    draft = "Pine Ridge";
    view.editing = true;
    save("editing");
    view.editing = false;
    name = draft;
    file = gpx::filenameBase({2026, 6, 14, 9, 12, 0}, name) + ".gpx";
    view.utc = {2026, 6, 14, 9, 32, 30};
    view.recording = view.hasUtc = true;
    view.mode = 3;
    view.satellites = 12;
    view.latitude = 46.512384;
    view.longitude = -121.743218;
    view.points = 124;
    view.waypoints = 3;
    save("recording");
    view.locked = true;
    view.progress = 2;
    save("locked");
    view.locked = view.recording = false;
    view.utc.minute = 38;
    view.points = 160;
    view.latitude = 46.514529;
    view.longitude = -121.739461;
    save("stopped");
}
