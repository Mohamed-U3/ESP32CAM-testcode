/**
 * @file test_main.cpp
 * @brief Unit tests for vision::MotionDetector (run with `pio test -e native`).
 */
#include <unity.h>

#include <cstring>
#include <vector>

#include "motion_detector.h"

using vision::BoundingBox;
using vision::MotionDetector;
using vision::MotionDetectorConfig;

namespace {

constexpr uint16_t kW = 40;
constexpr uint16_t kH = 30;

std::vector<uint8_t> flatFrame(uint8_t value) {
    return std::vector<uint8_t>(kW * kH, value);
}

void paintRect(std::vector<uint8_t>& img, int x, int y, int w, int h, uint8_t value) {
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx) img[yy * kW + xx] = value;
}

MotionDetector makeDetector(bool dilate = true) {
    MotionDetectorConfig cfg;
    cfg.dilate = dilate;
    cfg.minBlobPixels = 4;
    MotionDetector d(cfg);
    TEST_ASSERT_TRUE(d.begin(kW, kH));
    return d;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_begin_rejects_invalid_sizes() {
    MotionDetector d;
    TEST_ASSERT_FALSE(d.begin(0, 10));
    TEST_ASSERT_FALSE(d.begin(10, 0));
    TEST_ASSERT_FALSE(d.begin(1000, 1000));  // exceeds kMaxPixels
    TEST_ASSERT_TRUE(d.begin(80, 60));
}

void test_first_frame_only_primes_background() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto frame = flatFrame(100);
    paintRect(frame, 5, 5, 6, 6, 250);
    TEST_ASSERT_FALSE(d.hasBackground());
    TEST_ASSERT_EQUAL_UINT(0, d.process(frame.data(), boxes, 4));
    TEST_ASSERT_TRUE(d.hasBackground());
}

void test_static_scene_has_no_objects() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto frame = flatFrame(100);
    d.process(frame.data(), boxes, 4);
    for (int i = 0; i < 5; ++i) TEST_ASSERT_EQUAL_UINT(0, d.process(frame.data(), boxes, 4));
}

void test_detects_single_object_with_exact_box() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto bg = flatFrame(100);
    d.process(bg.data(), boxes, 4);

    auto frame = bg;
    paintRect(frame, 10, 8, 6, 5, 200);
    const size_t n = d.process(frame.data(), boxes, 4);
    TEST_ASSERT_EQUAL_UINT(1, n);
    // Dilation compensation must restore the true extent.
    TEST_ASSERT_EQUAL_UINT16(10, boxes[0].x);
    TEST_ASSERT_EQUAL_UINT16(8, boxes[0].y);
    TEST_ASSERT_EQUAL_UINT16(6, boxes[0].width);
    TEST_ASSERT_EQUAL_UINT16(5, boxes[0].height);
}

void test_detects_darker_objects_too() {
    MotionDetector d = makeDetector(false);
    BoundingBox boxes[4];
    auto bg = flatFrame(180);
    d.process(bg.data(), boxes, 4);
    auto frame = bg;
    paintRect(frame, 2, 2, 4, 4, 20);
    TEST_ASSERT_EQUAL_UINT(1, d.process(frame.data(), boxes, 4));
    TEST_ASSERT_EQUAL_UINT32(16, boxes[0].pixelCount);
}

void test_separate_objects_sorted_by_size() {
    MotionDetector d = makeDetector(false);
    BoundingBox boxes[4];
    auto bg = flatFrame(50);
    d.process(bg.data(), boxes, 4);

    auto frame = bg;
    paintRect(frame, 1, 1, 3, 3, 200);    // 9 px
    paintRect(frame, 20, 10, 8, 8, 200);  // 64 px
    paintRect(frame, 32, 22, 5, 5, 200);  // 25 px
    const size_t n = d.process(frame.data(), boxes, 4);
    TEST_ASSERT_EQUAL_UINT(3, n);
    TEST_ASSERT_EQUAL_UINT32(64, boxes[0].pixelCount);
    TEST_ASSERT_EQUAL_UINT32(25, boxes[1].pixelCount);
    TEST_ASSERT_EQUAL_UINT32(9, boxes[2].pixelCount);
}

void test_diagonal_pixels_are_one_object() {
    MotionDetector d = makeDetector(false);
    BoundingBox boxes[4];
    auto bg = flatFrame(50);
    d.process(bg.data(), boxes, 4);
    auto frame = bg;
    for (int i = 0; i < 6; ++i) frame[(5 + i) * kW + (5 + i)] = 255;  // 8-connected diagonal
    TEST_ASSERT_EQUAL_UINT(1, d.process(frame.data(), boxes, 4));
    TEST_ASSERT_EQUAL_UINT16(6, boxes[0].width);
    TEST_ASSERT_EQUAL_UINT16(6, boxes[0].height);
}

void test_u_shape_merges_via_union_find() {
    // The two arms of a "U" get different provisional labels that must merge.
    MotionDetector d = makeDetector(false);
    BoundingBox boxes[4];
    auto bg = flatFrame(50);
    d.process(bg.data(), boxes, 4);
    auto frame = bg;
    paintRect(frame, 5, 5, 2, 10, 220);   // left arm
    paintRect(frame, 15, 5, 2, 10, 220);  // right arm
    paintRect(frame, 5, 14, 12, 2, 220);  // bottom
    TEST_ASSERT_EQUAL_UINT(1, d.process(frame.data(), boxes, 4));
    TEST_ASSERT_EQUAL_UINT16(12, boxes[0].width);
    TEST_ASSERT_EQUAL_UINT16(11, boxes[0].height);
}

void test_small_noise_is_filtered() {
    MotionDetector d = makeDetector(false);
    BoundingBox boxes[4];
    auto bg = flatFrame(50);
    d.process(bg.data(), boxes, 4);
    auto frame = bg;
    frame[3 * kW + 3] = 255;  // single pixel
    frame[20 * kW + 30] = 0;  // single pixel
    TEST_ASSERT_EQUAL_UINT(0, d.process(frame.data(), boxes, 4));
}

void test_below_threshold_change_is_ignored() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto bg = flatFrame(100);
    d.process(bg.data(), boxes, 4);
    auto frame = bg;
    paintRect(frame, 10, 10, 8, 8, 100 + 20);  // default threshold is 25
    TEST_ASSERT_EQUAL_UINT(0, d.process(frame.data(), boxes, 4));
}

void test_global_change_resets_background() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto dark = flatFrame(30);
    auto bright = flatFrame(200);
    d.process(dark.data(), boxes, 4);
    TEST_ASSERT_EQUAL_UINT(0, d.process(bright.data(), boxes, 4));  // lights on
    TEST_ASSERT_TRUE(d.lastForegroundRatio() > 0.9f);
    TEST_ASSERT_EQUAL_UINT(0, d.process(bright.data(), boxes, 4));  // re-primed, quiet
}

void test_stationary_object_is_eventually_absorbed() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto bg = flatFrame(100);
    d.process(bg.data(), boxes, 4);
    auto frame = bg;
    paintRect(frame, 10, 10, 6, 6, 160);
    TEST_ASSERT_EQUAL_UINT(1, d.process(frame.data(), boxes, 4));
    size_t n = 1;
    for (int i = 0; i < 2000 && n > 0; ++i) n = d.process(frame.data(), boxes, 4);
    TEST_ASSERT_EQUAL_UINT(0, n);
}

void test_max_out_limits_results() {
    MotionDetector d = makeDetector(false);
    BoundingBox boxes[2];
    auto bg = flatFrame(50);
    d.process(bg.data(), boxes, 2);
    auto frame = bg;
    paintRect(frame, 1, 1, 3, 3, 200);
    paintRect(frame, 10, 1, 4, 4, 200);
    paintRect(frame, 20, 1, 5, 5, 200);
    TEST_ASSERT_EQUAL_UINT(2, d.process(frame.data(), boxes, 2));
    TEST_ASSERT_EQUAL_UINT32(25, boxes[0].pixelCount);
}

void test_reset_reprimes() {
    MotionDetector d = makeDetector();
    BoundingBox boxes[4];
    auto bg = flatFrame(100);
    d.process(bg.data(), boxes, 4);
    d.reset();
    TEST_ASSERT_FALSE(d.hasBackground());
    auto frame = bg;
    paintRect(frame, 10, 10, 6, 6, 250);
    TEST_ASSERT_EQUAL_UINT(0, d.process(frame.data(), boxes, 4));  // becomes the new background
    TEST_ASSERT_EQUAL_UINT(0, d.process(frame.data(), boxes, 4));
}

void test_scaled_box() {
    BoundingBox b;
    b.x = 2;
    b.y = 3;
    b.width = 4;
    b.height = 5;
    b.pixelCount = 10;
    const BoundingBox s = b.scaled(8);
    TEST_ASSERT_EQUAL_UINT16(16, s.x);
    TEST_ASSERT_EQUAL_UINT16(24, s.y);
    TEST_ASSERT_EQUAL_UINT16(32, s.width);
    TEST_ASSERT_EQUAL_UINT16(40, s.height);
    TEST_ASSERT_EQUAL_UINT32(640, s.pixelCount);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_begin_rejects_invalid_sizes);
    RUN_TEST(test_first_frame_only_primes_background);
    RUN_TEST(test_static_scene_has_no_objects);
    RUN_TEST(test_detects_single_object_with_exact_box);
    RUN_TEST(test_detects_darker_objects_too);
    RUN_TEST(test_separate_objects_sorted_by_size);
    RUN_TEST(test_diagonal_pixels_are_one_object);
    RUN_TEST(test_u_shape_merges_via_union_find);
    RUN_TEST(test_small_noise_is_filtered);
    RUN_TEST(test_below_threshold_change_is_ignored);
    RUN_TEST(test_global_change_resets_background);
    RUN_TEST(test_stationary_object_is_eventually_absorbed);
    RUN_TEST(test_max_out_limits_results);
    RUN_TEST(test_reset_reprimes);
    RUN_TEST(test_scaled_box);
    return UNITY_END();
}
