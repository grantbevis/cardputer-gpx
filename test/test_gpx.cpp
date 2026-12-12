#define GPX_STORAGE_TEST
#include "../src/gpx_store.h"
#include "../src/logger_policy.h"
#include <cstdlib>
#include <iterator>
#include "../src/control_lock.h"
#include "../src/gpx.h"

#include <cmath>
#include <fstream>
#include <string>

#ifdef GPX_NATIVE_STANDALONE
#include <cassert>
#define TEST_ASSERT_TRUE(condition) assert(condition)
#define TEST_ASSERT_FALSE(condition) assert(!(condition))
#define TEST_ASSERT_EQUAL_UINT(a,b) assert((a) == (b))
#define RUN_TEST(test) test()
#define UNITY_BEGIN() ((void)0)
#define UNITY_END() 0
#else
#include <unity.h>
#endif

void setUp() {}
void tearDown() {}

namespace {

const gpx::Utc sessionTime{2026, 11, 29, 15, 30, 12};
const gpx::Point samplePoint{
    51.5007, -0.1246, 12.3, {2026, 11, 29, 15, 30, 22}, 1, 3, 9, 1.1, 1.9
};

void test_utc_and_filename() {
    const gpx::Utc utc{2027, 1, 2, 3, 4, 5};
    TEST_ASSERT_TRUE(gpx::isoTime(utc) == "2027-01-02T03:04:05Z");
    TEST_ASSERT_TRUE(gpx::filenameBase(utc, "Sample Track & Name") ==
                     "2027-01-02_0304Z-sample-track-name");
    TEST_ASSERT_TRUE(gpx::filenameBase(utc, " --<>&-- ") == "2027-01-02_0304Z");
    TEST_ASSERT_TRUE(gpx::slug(" -__A  - b9-  ") == "__a-b9");
    const std::string longName(32, 'a');
    TEST_ASSERT_TRUE(gpx::filenameBase(utc, longName) == "2027-01-02_0304Z-" + longName);
}

void test_headers_and_escaping() {
    TEST_ASSERT_TRUE(gpx::xmlEscape("Sample & <Track>") == "Sample &amp; &lt;Track&gt;");
    TEST_ASSERT_TRUE(gpx::xmlEscape("A\x01" "B") == "AB");
    const auto header = gpx::trackHeader(sessionTime, "Sample & <Track>");
    TEST_ASSERT_TRUE(header.find("xmlns=\"http://www.topografix.com/GPX/1/1\"") != std::string::npos);
    TEST_ASSERT_TRUE(header.find("<metadata><time>2026-11-29T15:30:12Z</time></metadata>") !=
                     std::string::npos);
    TEST_ASSERT_TRUE(header.find("<trk><name>Sample &amp; &lt;Track&gt;</name>") !=
                     std::string::npos);
    TEST_ASSERT_TRUE(gpx::trackHeader(sessionTime, "").find("<name>") == std::string::npos);
    TEST_ASSERT_TRUE(gpx::trackHeader(sessionTime, "&&").find("<name>") == std::string::npos);
}

void test_track_point_and_fix() {
    TEST_ASSERT_TRUE(gpx::trackPoint(samplePoint) ==
                     "<trkpt lat=\"51.500700\" lon=\"-0.124600\"><ele>12.3</ele>"
                     "<time>2026-11-29T15:30:22Z</time><fix>3d</fix><sat>9</sat>"
                     "<hdop>1.1</hdop><pdop>1.9</pdop></trkpt>\n");
    TEST_ASSERT_TRUE(std::string(gpx::fixName(0, 3)) == "none");
    TEST_ASSERT_TRUE(std::string(gpx::fixName(1, 1)) == "none");
    TEST_ASSERT_TRUE(std::string(gpx::fixName(1, 2)) == "2d");
    TEST_ASSERT_TRUE(std::string(gpx::fixName(1, 3)) == "3d");
    TEST_ASSERT_TRUE(std::string(gpx::fixName(2, 3)) == "dgps");
    TEST_ASSERT_TRUE(std::string(gpx::fixName(3, 3)) == "pps");
    auto point = samplePoint;
    point.longitude = 179.9999999;
    point.elevation = NAN;
    point.pdop = NAN;
    const auto pointXml = gpx::trackPoint(point);
    TEST_ASSERT_TRUE(pointXml.find("lon=\"-180.000000\"") != std::string::npos);
    TEST_ASSERT_TRUE(pointXml.find("<ele>") == std::string::npos);
    TEST_ASSERT_TRUE(pointXml.find("<pdop>") == std::string::npos);
}

void test_waypoint_file() {
    const auto file = gpx::waypointFile(sessionTime, {samplePoint, samplePoint, samplePoint});
    const auto first = file.find("<name>WPT001</name><fix>");
    const auto second = file.find("<name>WPT002</name><fix>");
    const auto third = file.find("<name>WPT003</name><fix>");
    TEST_ASSERT_TRUE(first < second && second < third && third < file.size());
    TEST_ASSERT_TRUE(file.find("<trk>") == std::string::npos);
    TEST_ASSERT_TRUE(file.find(gpx::fileTrailer) == file.size() - sizeof(gpx::fileTrailer) + 1);
}

int writeSamples(const char* trackPath, const char* waypointPath) {
    std::ofstream track(trackPath);
    std::ofstream waypoints(waypointPath);
    track << gpx::trackHeader(sessionTime, "Sample Track & Name") << gpx::segmentStart
          << gpx::trackPoint(samplePoint) << gpx::segmentBreak << gpx::trackPoint(samplePoint)
          << gpx::segmentTrailer;
    waypoints << gpx::waypointFile(sessionTime, {samplePoint, samplePoint, samplePoint});
    track.close();
    waypoints.close();
    return track && waypoints ? 0 : 1;
}

}  // namespace

static void test_control_lock() {
    ControlLock lock;
    constexpr int letterL = 35;
    auto press = [&](int key) { return lock.consume(key, key == letterL, false); };
    auto tap = [&](int key) {
        bool consumed = press(key);
        press(ControlLock::released);
        return consumed;
    };
    TEST_ASSERT_FALSE(lock.consume(letterL, true, true));
    for (int key = 0; key < 56; ++key) {
        if (key != letterL) TEST_ASSERT_FALSE(tap(key));
        TEST_ASSERT_TRUE(tap(letterL));
        TEST_ASSERT_TRUE(lock.locked);
        TEST_ASSERT_EQUAL_UINT(0, lock.progress);
        for (int i = 0; i < 10; ++i) TEST_ASSERT_TRUE(press(key));
        TEST_ASSERT_EQUAL_UINT(1, lock.progress);
        press(ControlLock::released);
        TEST_ASSERT_TRUE(tap((key + 1) % 56));
        TEST_ASSERT_EQUAL_UINT(1, lock.progress);
        TEST_ASSERT_TRUE(tap(ControlLock::chord));
        TEST_ASSERT_EQUAL_UINT(0, lock.progress);
        TEST_ASSERT_TRUE(tap(key));
        TEST_ASSERT_TRUE(tap(key));
        TEST_ASSERT_EQUAL_UINT(2, lock.progress);
        TEST_ASSERT_TRUE(lock.locked);
        TEST_ASSERT_TRUE(press(key));
        TEST_ASSERT_FALSE(lock.locked);
        TEST_ASSERT_TRUE(press(key));
        press(ControlLock::released);
        TEST_ASSERT_FALSE(tap(0));
    }
}

static void test_logger_policy() {
    TEST_ASSERT_TRUE(logger::freshUtc(1999));
    TEST_ASSERT_FALSE(logger::freshUtc(2000));
    TEST_ASSERT_FALSE(logger::freshUtc(UINT32_MAX));
    TEST_ASSERT_EQUAL_UINT(5, logger::savedInterval(1));
    TEST_ASSERT_EQUAL_UINT(5, logger::savedInterval(2));
    TEST_ASSERT_EQUAL_UINT(10, logger::savedInterval(0));
    for (auto i : logger::intervals) {
        TEST_ASSERT_TRUE(i >= 5);
        TEST_ASSERT_EQUAL_UINT(i, logger::savedInterval(i));
    }
    logger::KeyActivity activity;
    TEST_ASSERT_TRUE(activity.update(1));
    TEST_ASSERT_FALSE(activity.update(1));
    TEST_ASSERT_TRUE(activity.update(3));
    TEST_ASSERT_FALSE(activity.update(1));
    TEST_ASSERT_FALSE(activity.update(0));
    TEST_ASSERT_TRUE(activity.update(1));
}

static std::string contents(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static void test_sd_recovery() {
    using namespace gpxStore;
    char temp[] = "/tmp/gpx-test-XXXXXX";
    char cwd[4096];
    TEST_ASSERT_TRUE(getcwd(cwd, sizeof(cwd)) && mkdtemp(temp) && chdir(temp) == 0);
    TEST_ASSERT_TRUE(recover());
    const std::string file = "track.gpx";
    const auto path = documentPath(file);
    const auto txn = workPath(file, ".txn");
    const std::string end = gpx::segmentTrailer;
    std::string prefix = "<gpx><trk><trkseg>";
    TEST_ASSERT_TRUE(publish(file, 0, prefix + end) == Result::saved);
    TEST_ASSERT_TRUE(publish(file, 0, "overwrite") == Result::failed);
    const std::string point = "<trkpt lat=\"1\" lon=\"2\"><ele>10</ele></trkpt>\n";
    for (int i = 0; i < 100; ++i) {
        TEST_ASSERT_TRUE(publish(file, prefix.size(), point + end) == Result::saved);
        prefix += point;
    }
    TEST_ASSERT_TRUE(contents(path) == prefix + end);
    TEST_ASSERT_TRUE(prepare(file, prefix.size(), point + end));
    TEST_ASSERT_TRUE(contents(txn).size() <= sector + point.size() + end.size() + 12);
    std::fstream damaged(path, std::ios::in | std::ios::out);
    damaged.seekp(prefix.size() - 2);
    damaged << "broken";
    damaged.close();
    TEST_ASSERT_TRUE(recover());
    prefix += point;
    TEST_ASSERT_TRUE(contents(path) == prefix + end && !exists(txn));

    TEST_ASSERT_TRUE(prepare(file, prefix.size(), point + end));
    auto refuse = [](const char*) { errno = EACCES; return -1; };
    TEST_ASSERT_TRUE(replay(file, refuse) == Result::cleanupFailed);
    prefix += point;
    TEST_ASSERT_TRUE(contents(path) == prefix + end && exists(txn));
    TEST_ASSERT_TRUE(recover());
    TEST_ASSERT_TRUE(contents(path) == prefix + end && !exists(txn));

    TEST_ASSERT_TRUE(prepare(file, prefix.size(), point + end));
    std::ofstream(txn, std::ios::app) << "x";
    TEST_ASSERT_FALSE(recover());
    TEST_ASSERT_TRUE(contents(path) == prefix + end && exists(txn));
    TEST_ASSERT_TRUE(unlink(txn.c_str()) == 0);
    TEST_ASSERT_TRUE(rename(path.c_str(), workPath(file, ".bak").c_str()) == 0);
    std::ofstream(workPath(file, ".tmp")) << "partial";
    TEST_ASSERT_TRUE(recover());
    TEST_ASSERT_TRUE(contents(path) == prefix + end);
    TEST_ASSERT_TRUE(unlink(path.c_str()) == 0);
    TEST_ASSERT_TRUE(rmdir(workDirectory) == 0 && rmdir(directory) == 0);
    TEST_ASSERT_TRUE(chdir(cwd) == 0 && rmdir(temp) == 0);
}

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--sample") {
        return writeSamples(argv[2], argv[3]);
    }
    UNITY_BEGIN();
    RUN_TEST(test_logger_policy);
    RUN_TEST(test_sd_recovery);
    RUN_TEST(test_control_lock);
    RUN_TEST(test_utc_and_filename);
    RUN_TEST(test_headers_and_escaping);
    RUN_TEST(test_track_point_and_fix);
    RUN_TEST(test_waypoint_file);
    return UNITY_END();
}
