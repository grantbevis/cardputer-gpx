#pragma once

#include "gpx.h"
#include <cstdint>
#include <cstring>
#include <string>

namespace ui {
constexpr size_t maxNameLength = 32;

// Text references are borrowed for a single synchronous draw.
struct View {
    const std::string& trackName;
    const std::string& trackFile;
    const std::string& editName;
    const char* lastError = "";
    gpx::Utc utc {};
    double latitude = 0, longitude = 0;
    unsigned mode = 0, satellites = 0, interval = 10;
    unsigned points = 0, waypoints = 0, progress = 0;
    bool hasUtc = false, recording = false, editing = false;
    bool locked = false, showUnlocked = false, dimmed = false;
};

constexpr uint16_t color565(unsigned r, unsigned g, unsigned b) {
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}

// Dracula palette converted to the display's native RGB565.
namespace theme {
constexpr auto bg = color565(0x28, 0x2a, 0x36);
constexpr auto panel = color565(0x44, 0x47, 0x5a);
constexpr auto text = color565(0xf8, 0xf8, 0xf2);
constexpr auto purple = color565(0xbd, 0x93, 0xf9);
constexpr auto cyan = color565(0x8b, 0xe9, 0xfd);
constexpr auto green = color565(0x50, 0xfa, 0x7b);
constexpr auto pink = color565(0xff, 0x79, 0xc6);
constexpr auto orange = color565(0xff, 0xb8, 0x6c);
constexpr auto red = color565(0xff, 0x55, 0x55);
constexpr auto yellow = color565(0xf1, 0xfa, 0x8c);
}

template<class Canvas>
struct Renderer {
    Canvas& canvas;
    const View& view;

    void draw() {
        canvas.fillScreen(theme::bg);
        canvas.setTextWrap(false);
        if (view.editing) drawEditor();
        else drawDashboard();
    }

    void pen(int x, int y, uint16_t color, int size = 1) {
        canvas.setTextSize(size);
        canvas.setTextColor(color);
        canvas.setCursor(x, y);
    }

    void shortcut(int x, const char* key, const char* action) {
        const int width = 6 * std::strlen(key) + 6;
        canvas.fillRoundRect(x, 120, width, 12, 2, theme::purple);
        pen(x + 3, 122, theme::bg);
        canvas.print(key);
        pen(x + width + 3, 122, theme::text);
        canvas.print(action);
    }

    void drawEditor() {
        using namespace theme;
        pen(8, 10, purple);
        canvas.print("NEXT TRACK");
        pen(202, 10, view.editName.size() == maxNameLength ? orange : cyan);
        canvas.printf("%2u/%u", unsigned(view.editName.size()), unsigned(maxNameLength));
        pen(8, 31, text, 2);
        canvas.print("Track name");
        canvas.fillRoundRect(7, 55, 226, 25, 4, panel);
        canvas.drawRoundRect(7, 55, 226, 25, 4, purple);
        pen(15, 64, text);
        canvas.print(view.editName.c_str());
        canvas.fillRect(15 + 6 * view.editName.size(), 62, 2, 12, pink);
        pen(9, 91, cyan);
        canvas.print("Leave blank for a timestamp only.");
        shortcut(7, "Enter", "Save");
        shortcut(81, "Del", "Erase");
        shortcut(151, "Fn + `", "Cancel");
    }

    void drawDashboard() {
        using namespace theme;
        const bool located = view.mode >= 2;
        const bool rec = view.recording;

        canvas.fillRoundRect(5, 3, 55, 15, 3, rec ? red : purple);
        if (rec) {
            canvas.fillCircle(16, 10, 3, bg);
        } else {
            canvas.fillRect(12, 8, 5, 5, bg);
        }
        pen(23, 7, bg);
        canvas.print(rec ? "REC" : "STOP");
        pen(74, 7, !located ? orange : view.mode == 3 ? green : yellow);
        canvas.print(!located ? "NO FIX" : view.mode == 3 ? "3D FIX" : "2D FIX");
        pen(163, 7, cyan);
        const auto& utc = view.utc;
        if (view.hasUtc) {
            canvas.printf("%02u:%02u:%02u UTC", unsigned(utc.hour), unsigned(utc.minute),
                          unsigned(utc.second));
        } else {
            canvas.print("--:--:-- UTC");
        }

        // Signed longitude needs up to 11 cells at 12 pixels each.
        pen(7, 28, cyan);
        canvas.print("LAT");
        pen(7, 47, cyan);
        canvas.print("LON");
        pen(33, 24, text, 2);
        if (located) canvas.printf("%11.6f", view.latitude);
        else canvas.print("  --.------");
        pen(33, 43, text, 2);
        if (located) canvas.printf("%11.6f", view.longitude);
        else canvas.print("  --.------");
        canvas.drawFastVLine(174, 24, 34, panel);
        pen(183, 28, green);
        canvas.printf("SAT %3u", view.satellites);
        pen(183, 47, purple);
        canvas.printf("INT %2us", view.interval);

        canvas.fillRoundRect(5, 63, 230, 16, 3, panel);
        pen(11, 67, cyan);
        canvas.print("POINTS");
        pen(54, 67, text);
        canvas.printf("%u", view.points);
        pen(127, 67, pink);
        canvas.print("WPT");
        pen(153, 67, text);
        canvas.printf("%u", view.waypoints);

        pen(7, 84, purple);
        canvas.print(rec ? "NAME" : "NEXT");
        pen(39, 84, text);
        canvas.print(view.trackName.empty() ? "Auto (UTC)" : view.trackName.c_str());
        pen(7, 96, cyan);
        if (!view.trackFile.empty()) {
            constexpr size_t columns = 37;
            canvas.print(view.trackFile.substr(0, columns).c_str());
            if (view.trackFile.size() > columns) {
                pen(7, 106, cyan);
                canvas.print(view.trackFile.c_str() + columns);
            }
        } else {
            canvas.print(located ? "GPS ready" : "Searching for satellites...");
        }

        if (*view.lastError) {
            const int y = view.locked ? 98 : 117;
            canvas.fillRect(0, y, 240, 18, yellow);
            pen(6, y + 5, bg);
            canvas.print(view.lastError);
        }
        if (view.locked || (view.showUnlocked && !*view.lastError)) {
            const unsigned count = view.locked ? view.progress : 3;
            canvas.fillRect(0, 117, 240, 18, panel);
            pen(6, 122, view.locked ? pink : green);
            canvas.print(view.locked ? "LOCKED" : "UNLOCKED");
            pen(64, 122, text);
            if (view.locked) canvas.print("Same key x3");
            for (unsigned i = 0; i < 3; ++i) {
                const int x = 142 + 22 * i;
                canvas.fillRoundRect(x, 123, 18, 6, 2, i < count ? green : bg);
            }
            pen(215, 122, text);
            canvas.printf("%u/3", count);
        } else if (!*view.lastError) {
            shortcut(4, rec ? "2" : "1", rec ? "Stop" : "Start");
            shortcut(54, rec ? "w" : "n", rec ? "Mark" : "Name");
            shortcut(99, "i", "Int");
            shortcut(138, "d", view.dimmed ? "Bright" : "Dim");
            shortcut(196, "l", "Lock");
        }
    }

};
}  // namespace ui
