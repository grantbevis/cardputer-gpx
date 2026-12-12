#include <Arduino.h>
#include <esp32-hal-rgb-led.h>
#include <M5Cardputer.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <TinyGPSPlus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>

#include "fw_version.h"
#include "gpx.h"
#include "display_ui.h"
#include "control_lock.h"
#include "logger_policy.h"
#include "gpx_store.h"

namespace {

constexpr int gpsRx = 15;
constexpr int gpsTx = 13;
constexpr int sdClock = 40;
constexpr int sdMiso = 39;
constexpr int sdMosi = 14;
constexpr int sdCs = 12;
constexpr int loraNss = 5;
constexpr unsigned fixMaximumAge = 2000;
using logger::intervals;
logger::KeyActivity activity;
using ui::maxNameLength;

HardwareSerial gpsSerial(2);
// M5GFX 0.2.27 configures the Cardputer ADV LCD on SPI3/HSPI.
// Use the other general-purpose controller for the SD and LoRa wiring.
SPIClass sdSpi(FSPI);
TinyGPSPlus gps;
M5Canvas canvas(&M5Cardputer.Display);
Preferences preferences;

struct GsaFields {
    TinyGPSCustom mode;
    TinyGPSCustom pdop;

    explicit GsaFields(const char* sentence) : mode(gps, sentence, 2), pdop(gps, sentence, 15) {}
};

GsaFields gpsGsa("GPGSA"), mixedGsa("GNGSA"), glonassGsa("GLGSA"), galileoGsa("GAGSA"),
    beidouGsa("GBGSA"), legacyBeidouGsa("BDGSA"), qzssGsa("GQGSA");
GsaFields* const gsaFields[] = {
    &gpsGsa, &mixedGsa, &glonassGsa, &galileoGsa, &beidouGsa, &legacyBeidouGsa, &qzssGsa
};
TinyGPSCustom gpsQuality(gps, "GPGGA", 6), mixedQuality(gps, "GNGGA", 6);
TinyGPSCustom* const qualities[] = {&gpsQuality, &mixedQuality};

struct Session {
    gpx::Utc utc {};
    std::string trackFile;
    std::string waypointFile;
    size_t trackPrefix = 0;
    size_t waypointPrefix = 0;
    unsigned points = 0;
    unsigned waypoints = 0;
    uint32_t previousPoint = 0;
    bool recording = false;
    bool newSegment = false;
};

Session session;
std::string trackName;
std::string editName;
const char* lastError = "";
unsigned interval = 10;
bool editing = false;
bool dimmed = false;
bool preferencesReady = false;
bool redraw = true;
bool canvasReady = false;
uint8_t normalBrightness = 128;
uint32_t lastDraw = 0;
std::array<bool, 56> previousKeys {};
gpx::Utc receiverUtc {};

constexpr uint32_t screenTimeoutMs = 60000;
constexpr uint32_t pointPulseMs = 80;
constexpr int rgbPin = 21;
uint32_t lastActivity = 0;
uint32_t pulseStart = 0;
bool screenOff = false;
bool waking = false;
ControlLock controls;
bool showUnlocked = false;
uint32_t unlockedAt = 0;
bool pulsing = false;

void updateBrightness() {
    M5Cardputer.Display.setBrightness(pulsing ? 255 : screenOff ? 0 : dimmed ? 8 : normalBrightness);
}

void wakeScreen() {
    lastActivity = millis();
    if (screenOff) {
        screenOff = false;
        redraw = true;
        updateBrightness();
    }
}

void flashPoint() {
    // GPIO38 powers both the backlight and the Stamp-S3A RGB LED.
    // Leave it under M5GFX control and give the LED time to power up.
    pulsing = true;
    updateBrightness();
    delay(1);
    neopixelWrite(rgbPin, 0, 48, 0);
    pulseStart = millis();
}

void serviceDisplay(uint32_t now) {
    if (pulsing && now - pulseStart >= pointPulseMs) {
        neopixelWrite(rgbPin, 0, 0, 0);
        pulsing = false;
        updateBrightness();
    }
    if (!screenOff && now - lastActivity >= screenTimeoutMs) {
        controls.progress = 0;
        screenOff = true;
        updateBrightness();
        // Keep the panel black when a point pulse powers the backlight.
        M5Cardputer.Display.fillScreen(TFT_BLACK);
    }
}

void report(const char* message) {
    lastError = message;
    redraw = true;
    if (*message) {
        wakeScreen();
        Serial.println(message);
    }
}

TinyGPSCustom* newestQuality() {
    TinyGPSCustom* newest = nullptr;
    for (auto* field : qualities) {
        if (field->isValid() && (!newest || field->age() < newest->age())) {
            newest = field;
        }
    }
    return newest;
}

GsaFields* newestGsa() {
    GsaFields* newest = nullptr;
    for (auto* group : gsaFields) {
        if (group->mode.isValid() && (!newest || group->mode.age() < newest->mode.age())) {
            newest = group;
        }
    }
    return newest;
}

struct Fix {
    unsigned quality;
    unsigned mode;
    double pdop;
};

Fix currentFix() {
    auto* qualityField = newestQuality();
    auto* gsa = newestGsa();
    if (!gps.location.isValid() || gps.location.age() >= fixMaximumAge ||
        !qualityField || qualityField->age() >= fixMaximumAge ||
        !gsa || gsa->mode.age() >= fixMaximumAge) {
        return {0, 1, NAN};
    }
    const auto quality = static_cast<unsigned>(std::atoi(qualityField->value()));
    const auto mode = static_cast<unsigned>(std::atoi(gsa->mode.value()));
    if (quality > 5 || mode < 2 || mode > 3) {
        return {0, 1, NAN};
    }
    const char* pdop = gsa->pdop.value();
    return {quality, mode, *pdop && gsa->pdop.age() < fixMaximumAge ? std::atof(pdop) : NAN};
}

void observeFix() {
    if (session.recording) {
        const auto fix = currentFix();
        if (!fix.quality || fix.mode != 3) {
            session.newSegment = true;
        }
    }
}

void drainGps() {
    while (gpsSerial.available()) {
        if (gps.encode(static_cast<char>(gpsSerial.read()))) {
            // TinyGPSPlus commits the date on RMC and the time on both RMC
            // and GGA. Capture them together to avoid pairing a post-midnight
            // GGA time with the previous day's RMC date.
            if (gps.date.isUpdated() && gps.date.isValid() && gps.time.isValid()) {
                receiverUtc = {gps.date.year(), gps.date.month(), gps.date.day(),
                               gps.time.hour(), gps.time.minute(), gps.time.second()};
            }
            observeFix();
        }
    }
}

bool gpsUtc(gpx::Utc& utc) {
    if (!logger::freshUtc(gps.date.age())) return false;
    utc = receiverUtc;
    if (utc.year < 2000 || utc.month < 1 || utc.month > 12 ||
        utc.hour >= 24 || utc.minute >= 60 || utc.second >= 60) {
        return false;
    }
    constexpr unsigned monthLengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leapYear = utc.year % 4 == 0 && (utc.year % 100 != 0 || utc.year % 400 == 0);
    const unsigned daysInMonth = monthLengths[utc.month - 1] + (utc.month == 2 && leapYear);
    return utc.day >= 1 && utc.day <= daysInMonth;
}

gpx::Point gpsPoint(const Fix& fix, const gpx::Utc& utc) {
    return {gps.location.lat(), gps.location.lng(),
            gps.altitude.isValid() ? gps.altitude.meters() : NAN,
            utc, fix.quality, fix.mode,
            gps.satellites.isValid() ? gps.satellites.value() : 0,
            gps.hdop.isValid() ? gps.hdop.hdop() : NAN, fix.pdop};
}

bool mountCard() {
    SD.end();
    if (!SD.begin(sdCs, sdSpi) || SD.cardType() == CARD_NONE) {
        SD.end();
        report("SD card missing or unreadable");
        return false;
    }
    if (!gpxStore::recover()) {
        SD.end();
        report(gpxStore::recoveryError);
        return false;
    }
    return true;
}

void startRecording() {
    if (session.recording || !mountCard()) {
        return;
    }
    gpx::Utc utc {};
    if (!gpsUtc(utc)) {
        report("Waiting for GPS UTC");
        return;
    }

    const auto base = gpx::filenameBase(utc, trackName);
    std::string stem = base;
    for (unsigned sequence = 2;
         gpxStore::occupied(stem + ".gpx") || gpxStore::occupied(stem + "-wpt.gpx");
         ++sequence) {
        stem = base + '_' + std::to_string(sequence);
    }

    const auto header = gpx::trackHeader(utc, trackName);
    const auto filename = stem + ".gpx";
    if (gpxStore::publish(filename, 0, header + gpx::trackTrailer) != gpxStore::Result::saved) {
        report("SD write failed");
        SD.end();
        return;
    }

    session = Session {};
    session.utc = utc;
    session.trackFile = filename;
    session.waypointFile = stem + "-wpt.gpx";
    session.trackPrefix = header.size();
    session.recording = true;
    report("");
    Serial.printf("REC %s\n", filename.c_str());
}

void stopRecording() {
    if (session.recording) {
        session.recording = false;
        redraw = true;
        Serial.printf("STOP %s (%u points)\n", session.trackFile.c_str(), session.points);
    }
}

void writeFailed(const char* reason = "SD write failed") {
    stopRecording();
    report(reason);
    SD.end();
}

void logPoint(uint32_t now) {
    if (!session.recording) {
        return;
    }
    const auto fix = currentFix();
    gpx::Utc utc {};
    if (!fix.quality || fix.mode != 3 || !gpsUtc(utc)) {
        session.newSegment = true;
        return;
    }
    if (session.points && now - session.previousPoint < interval * 1000UL) {
        return;
    }
    std::string addition;
    if (!session.points) {
        addition = gpx::segmentStart;
    } else if (session.newSegment) {
        addition = gpx::segmentBreak;
    }
    const auto point = gpsPoint(fix, utc);
    addition += gpx::trackPoint(point);
    session.newSegment = false;
    const auto result = gpxStore::publish(session.trackFile, session.trackPrefix,
                                          addition + gpx::segmentTrailer);
    if (result == gpxStore::Result::failed) {
        writeFailed();
        return;
    }

    session.trackPrefix += addition.size();
    session.previousPoint = now;
    ++session.points;
    flashPoint();
    if (result == gpxStore::Result::cleanupFailed) writeFailed("Point saved; SD cleanup failed");
    redraw = true;
    Serial.printf("Point %u %s %.6f %.6f\n", session.points, gpx::isoTime(utc).c_str(),
                  point.latitude, point.longitude);
}

void dropWaypoint() {
    if (!session.recording) {
        report("Start recording to add a waypoint");
        return;
    }
    const auto fix = currentFix();
    gpx::Utc utc {};
    if (!fix.quality || fix.mode < 2 || !gpsUtc(utc)) {
        report("Waypoint needs a GPS fix");
        return;
    }
    std::string addition;
    if (!session.waypoints) {
        addition = gpx::waypointHeader(session.utc);
    }
    addition += gpx::waypoint(gpsPoint(fix, utc), session.waypoints + 1);
    const auto result = gpxStore::publish(session.waypointFile, session.waypointPrefix,
                                          addition + gpx::fileTrailer);
    if (result == gpxStore::Result::failed) {
        writeFailed();
        return;
    }
    session.waypointPrefix += addition.size();
    ++session.waypoints;
    if (result == gpxStore::Result::cleanupFailed) writeFailed("WPT saved; SD cleanup failed");
    else report("");
    Serial.printf("Waypoint WPT%03u\n", session.waypoints);
}

void cycleInterval() {
    const auto current = std::find(std::begin(intervals), std::end(intervals), interval);
    const auto next = current + 1;
    interval = next == std::end(intervals) ? intervals[0] : *next;
    if (!preferencesReady || preferences.putUInt("interval", interval) == 0) {
        report("Could not save interval");
    } else {
        report("");
    }
    Serial.printf("Interval %u s\n", interval);
}

void handleKey(char key) {
    switch (key) {
        case '1':
            startRecording();
            break;
        case '2':
            stopRecording();
            break;
        case 'i':
            cycleInterval();
            break;
        case 'w':
            dropWaypoint();
            break;
        case 'n':
            if (session.recording) {
                report("Stop before changing track name");
            } else {
                editName = trackName;
                editing = true;
                report("");
            }
            break;
        case 'd':
            dimmed = !dimmed;
            updateBrightness();
            redraw = true;
            break;
    }
}

void handleKeys() {
    auto& keyboard = M5Cardputer.Keyboard;
    uint64_t down = 0;
    for (const auto& pos : keyboard.keyList()) {
        const unsigned index = pos.y * 14 + pos.x;
        if (index < 56) down |= uint64_t{1} << index;
    }
    const bool newPress = activity.update(down);
    if (down) {
        if (screenOff && !newPress) return;
        if (screenOff && !controls.locked) waking = true;
        if (newPress) wakeScreen();
        if (waking) return;  // Ignore the whole wake chord until release.
    } else {
        waking = false;
    }
    const auto& keys = keyboard.keyList();
    int physicalKey = keys.empty() ? ControlLock::released : ControlLock::chord;
    if (keys.size() == 1) {
        const auto& pos = *keys.begin();
        physicalKey = pos.y * 14 + pos.x;
    }
    const bool onlyL = keys.size() == 1 && keyboard.getKeyValue(*keys.begin()).value_first == 'l';
    const bool wasLocked = controls.locked;
    const unsigned previousProgress = controls.progress;
    if (controls.consume(physicalKey, onlyL, editing)) {
        if (wasLocked != controls.locked || previousProgress != controls.progress) {
            redraw = true;
            showUnlocked = !controls.locked;
            unlockedAt = millis();
        }
        previousKeys.fill(false);
        return;
    }
    const auto& state = keyboard.keysState();
    std::array<bool, 56> pressed {};
    for (const auto& pos : keyboard.keyList()) {
        const size_t index = static_cast<size_t>(pos.y) * 14 + pos.x;
        if (index >= pressed.size()) {
            continue;
        }
        pressed[index] = true;
        if (previousKeys[index]) {
            continue;
        }
        const char raw = keyboard.getKeyValue(pos).value_first;
        const char key = static_cast<char>(keyboard.getKey(pos));
        if (editing) {
            if (raw == KEY_ENTER) {
                trackName = gpx::slug(editName).empty() ? "" : editName;
                editing = false;
                Serial.printf("Track name %s\n", trackName.c_str());
            } else if (raw == '`' && state.fn) {
                editing = false;
            } else if (raw == KEY_BACKSPACE) {
                if (!editName.empty()) {
                    editName.pop_back();
                }
            } else if (key >= ' ' && key <= '~' && editName.size() < maxNameLength) {
                editName += key;
            }
            redraw = true;
        } else if (raw == KEY_ENTER) {
            startRecording();
        } else {
            handleKey(key);
        }
    }
    previousKeys = pressed;
}

void drawScreen(uint32_t now) {
    if (showUnlocked && now - unlockedAt >= 1200) {
        showUnlocked = false;
        redraw = true;
    }
    if (screenOff || !canvasReady || (!redraw && now - lastDraw < 1000)) return;
    redraw = false;
    lastDraw = now;
    ui::View view{trackName, session.trackFile, editName};
    view.editing = editing;
    if (!editing) {
        const auto fix = currentFix();
        view.mode = fix.quality ? fix.mode : 0;
        if (view.mode >= 2) {
            view.latitude = gps.location.lat();
            view.longitude = gps.location.lng();
            if (gps.satellites.isValid()) view.satellites = gps.satellites.value();
        }
        view.hasUtc = gpsUtc(view.utc);
        view.interval = interval;
        view.recording = session.recording;
        view.points = session.points;
        view.waypoints = session.waypoints;
        view.locked = controls.locked;
        view.progress = controls.progress;
        view.showUnlocked = showUnlocked;
        view.dimmed = dimmed;
        view.lastError = lastError;
    }
    ui::Renderer<M5Canvas>{canvas, view}.draw();
    canvas.pushSprite(0, 0);
}

}  // namespace

void setup() {
    Serial.begin(115200);
    Serial.printf("Cardputer GPX Logger %s\n", FW_VERSION);

    pinMode(loraNss, OUTPUT);
    digitalWrite(loraNss, HIGH);
    auto config = M5.config();
    M5Cardputer.begin(config, true);
    M5Cardputer.Display.setRotation(1);
    normalBrightness = M5Cardputer.Display.getBrightness();
    canvas.setColorDepth(16);
    canvasReady = canvas.createSprite(240, 135) != nullptr;
    if (!canvasReady) {
        Serial.println("Display buffer allocation failed");
    }

    gpsSerial.setRxBufferSize(2048);
    gpsSerial.begin(115200, SERIAL_8N1, gpsRx, gpsTx);
    sdSpi.begin(sdClock, sdMiso, sdMosi, sdCs);
    preferencesReady = preferences.begin("gpx-logger", false);
    if (preferencesReady) {
        const auto saved = preferences.getUInt("interval", interval);
        interval = logger::savedInterval(saved);
        if (saved != interval && preferences.putUInt("interval", interval) == 0) {
            report("Could not save interval");
        }
    }
    mountCard();
    lastActivity = millis();
}

void loop() {
    M5Cardputer.update();
    drainGps();
    handleKeys();
    logPoint(millis());
    serviceDisplay(millis());
    drawScreen(millis());
    delay(1);
}
