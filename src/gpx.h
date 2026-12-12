#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace gpx {

struct Utc {
    unsigned year, month, day, hour, minute, second;
};

struct Point {
    double latitude, longitude, elevation;
    Utc time;
    unsigned quality, mode, satellites;
    double hdop, pdop;
};

constexpr char fileTrailer[] = "</gpx>\n";
constexpr char trackTrailer[] = "</trk>\n</gpx>\n";
constexpr char segmentTrailer[] = "</trkseg>\n</trk>\n</gpx>\n";
constexpr char segmentStart[] = "<trkseg>\n";
constexpr char segmentBreak[] = "</trkseg>\n<trkseg>\n";

inline std::string isoTime(const Utc& utc) {
    char value[32];
    std::snprintf(value, sizeof(value), "%04u-%02u-%02uT%02u:%02u:%02uZ",
                  utc.year, utc.month, utc.day, utc.hour, utc.minute, utc.second);
    return value;
}

inline std::string slug(const std::string& name) {
    std::string result;
    for (char character : name) {
        if (character >= 'A' && character <= 'Z') {
            character += 'a' - 'A';
        }
        if (character == ' ') {
            character = '-';
        }
        if (character == '-') {
            if (!result.empty() && result.back() != '-') {
                result += character;
            }
        } else if ((character >= 'a' && character <= 'z') ||
                   (character >= '0' && character <= '9') || character == '_') {
            result += character;
        }
    }
    if (!result.empty() && result.back() == '-') {
        result.pop_back();
    }
    return result;
}

inline std::string filenameBase(const Utc& utc, const std::string& name) {
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%04u-%02u-%02u_%02u%02uZ",
                  utc.year, utc.month, utc.day, utc.hour, utc.minute);
    std::string result = stamp;
    const auto suffix = slug(name);
    if (!suffix.empty()) {
        result += '-';
        result += suffix;
    }
    return result;
}

inline std::string xmlEscape(const std::string& value) {
    std::string escaped;
    for (unsigned char character : value) {
        switch (character) {
            case '&': escaped += "&amp;"; break;
            case '<': escaped += "&lt;"; break;
            case '>': escaped += "&gt;"; break;
            default:
                if (character >= 0x20 || character == '\t' ||
                    character == '\n' || character == '\r') {
                    escaped += static_cast<char>(character);
                }
        }
    }
    return escaped;
}

inline const char* fixName(unsigned quality, unsigned mode) {
    if (quality == 0 || mode < 2) {
        return "none";
    }
    if (quality == 2 || quality == 4 || quality == 5) {
        return "dgps";
    }
    if (quality == 3) {
        return "pps";
    }
    return mode == 3 ? "3d" : "2d";
}

inline std::string waypointHeader(const Utc& utc) {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<gpx version=\"1.1\" creator=\"cardputer-gpx-logger\"\n"
           "     xmlns=\"http://www.topografix.com/GPX/1/1\"\n"
           "     xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"\n"
           "     xsi:schemaLocation=\"http://www.topografix.com/GPX/1/1 "
           "http://www.topografix.com/GPX/1/1/gpx.xsd\">\n"
           "<metadata><time>" + isoTime(utc) + "</time></metadata>\n";
}

inline std::string trackHeader(const Utc& utc, const std::string& name) {
    auto result = waypointHeader(utc);
    result += "<trk>";
    if (!slug(name).empty()) {
        result += "<name>" + xmlEscape(name) + "</name>";
    }
    result += '\n';
    return result;
}

inline std::string pointXml(const char* element, const Point& point, unsigned waypointNumber) {
    char value[64];
    // GPX longitude excludes +180; round across that boundary to -180.
    const double longitude = point.longitude >= 179.9999995 ? -180.0 : point.longitude;
    std::snprintf(value, sizeof(value), "<%s lat=\"%.6f\" lon=\"%.6f\">",
                  element, point.latitude, longitude);
    std::string result = value;
    if (std::isfinite(point.elevation)) {
        std::snprintf(value, sizeof(value), "<ele>%.1f</ele>", point.elevation);
        result += value;
    }
    result += "<time>" + isoTime(point.time) + "</time>";
    if (waypointNumber) {
        std::snprintf(value, sizeof(value), "<name>WPT%03u</name>", waypointNumber);
        result += value;
    }
    std::snprintf(value, sizeof(value), "<fix>%s</fix><sat>%u</sat>",
                  fixName(point.quality, point.mode), point.satellites);
    result += value;
    if (std::isfinite(point.hdop)) {
        std::snprintf(value, sizeof(value), "<hdop>%.1f</hdop>", point.hdop);
        result += value;
    }
    if (std::isfinite(point.pdop)) {
        std::snprintf(value, sizeof(value), "<pdop>%.1f</pdop>", point.pdop);
        result += value;
    }
    result += "</";
    result += element;
    result += ">\n";
    return result;
}

inline std::string trackPoint(const Point& point) {
    return pointXml("trkpt", point, 0);
}

inline std::string waypoint(const Point& point, unsigned number) {
    return pointXml("wpt", point, number);
}

inline std::string waypointFile(const Utc& utc, const std::vector<Point>& points) {
    auto result = waypointHeader(utc);
    unsigned number = 0;
    for (const auto& point : points) {
        result += waypoint(point, ++number);
    }
    result += fileTrailer;
    return result;
}

}  // namespace gpx
