/**
 * @file test_main.cpp
 * @brief Unit tests for vision::DistanceEstimator (run with `pio test -e native`).
 */
#include <unity.h>

#include <cstring>

#include "distance_estimator.h"

using vision::DistanceConfig;
using vision::DistanceEstimator;
using vision::DistanceReading;
using vision::Proximity;
using vision::Trend;

namespace {

DistanceConfig noSmoothing() {
    DistanceConfig c;
    c.focalLengthPx = 500.0f;
    c.objectWidthM = 0.20f;
    c.nearThresholdM = 0.5f;
    c.farThresholdM = 1.5f;
    c.hysteresisM = 0.1f;
    c.smoothingAlpha = 1.0f;
    c.trendDeadbandMps = 0.05f;
    c.lostFramesBeforeReset = 3;
    return c;
}

/** Pixel width at which the object appears at @p distance with the config above. */
float widthAt(float distance) {
    return 0.20f * 500.0f / distance;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_pinhole_distance() {
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, DistanceEstimator::pinholeDistance(500.0f, 0.2f, 100.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 2.0f, DistanceEstimator::pinholeDistance(500.0f, 0.2f, 50.0f));
}

void test_pinhole_rejects_invalid_input() {
    TEST_ASSERT_TRUE(DistanceEstimator::pinholeDistance(0.0f, 0.2f, 50.0f) < 0.0f);
    TEST_ASSERT_TRUE(DistanceEstimator::pinholeDistance(500.0f, -1.0f, 50.0f) < 0.0f);
    TEST_ASSERT_TRUE(DistanceEstimator::pinholeDistance(500.0f, 0.2f, 0.0f) < 0.0f);
}

void test_calibration_round_trip() {
    const float focal = DistanceEstimator::focalFromCalibration(120.0f, 1.25f, 0.3f);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 500.0f, focal);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.25f, DistanceEstimator::pinholeDistance(focal, 0.3f, 120.0f));
    TEST_ASSERT_TRUE(DistanceEstimator::focalFromCalibration(0.0f, 1.0f, 0.3f) < 0.0f);
}

void test_first_update_classifies_without_hysteresis() {
    DistanceEstimator e(noSmoothing());
    DistanceReading r = e.update(widthAt(0.4f), 0);
    TEST_ASSERT_TRUE(r.valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.4f, r.distanceM);
    TEST_ASSERT_EQUAL(Proximity::Near, r.proximity);
    TEST_ASSERT_EQUAL(Trend::Unknown, r.trend);

    e.reset();
    TEST_ASSERT_EQUAL(Proximity::Medium, e.update(widthAt(1.0f), 0).proximity);
    e.reset();
    TEST_ASSERT_EQUAL(Proximity::Far, e.update(widthAt(3.0f), 0).proximity);
}

void test_hysteresis_prevents_flicker() {
    const DistanceConfig c = noSmoothing();
    // Inside the hysteresis band the current zone is kept.
    TEST_ASSERT_EQUAL(Proximity::Near, DistanceEstimator::classify(0.55f, Proximity::Near, c));
    TEST_ASSERT_EQUAL(Proximity::Medium, DistanceEstimator::classify(0.45f, Proximity::Medium, c));
    TEST_ASSERT_EQUAL(Proximity::Far, DistanceEstimator::classify(1.45f, Proximity::Far, c));
    TEST_ASSERT_EQUAL(Proximity::Medium, DistanceEstimator::classify(1.55f, Proximity::Medium, c));
    // Crossing the band changes zone.
    TEST_ASSERT_EQUAL(Proximity::Medium, DistanceEstimator::classify(0.65f, Proximity::Near, c));
    TEST_ASSERT_EQUAL(Proximity::Near, DistanceEstimator::classify(0.35f, Proximity::Medium, c));
    TEST_ASSERT_EQUAL(Proximity::Far, DistanceEstimator::classify(1.65f, Proximity::Medium, c));
    // Jumps over a whole zone.
    TEST_ASSERT_EQUAL(Proximity::Far, DistanceEstimator::classify(3.0f, Proximity::Near, c));
    TEST_ASSERT_EQUAL(Proximity::Near, DistanceEstimator::classify(0.2f, Proximity::Far, c));
}

void test_trend_approaching_and_receding() {
    DistanceEstimator e(noSmoothing());
    e.update(widthAt(2.0f), 0);
    DistanceReading r = e.update(widthAt(1.8f), 100);
    TEST_ASSERT_EQUAL(Trend::Approaching, r.trend);
    TEST_ASSERT_TRUE(r.velocityMps < 0.0f);

    e.reset();
    e.update(widthAt(1.0f), 0);
    r = e.update(widthAt(1.3f), 100);
    TEST_ASSERT_EQUAL(Trend::Receding, r.trend);
    TEST_ASSERT_TRUE(r.velocityMps > 0.0f);

    e.reset();
    e.update(widthAt(1.0f), 0);
    r = e.update(widthAt(1.0f), 100);
    TEST_ASSERT_EQUAL(Trend::Steady, r.trend);
}

void test_smoothing_moves_toward_raw() {
    DistanceConfig c = noSmoothing();
    c.smoothingAlpha = 0.5f;
    DistanceEstimator e(c);
    e.update(widthAt(1.0f), 0);
    const DistanceReading r = e.update(widthAt(2.0f), 100);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2.0f, r.rawDistanceM);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.5f, r.distanceM);
}

void test_missing_frames_hold_then_reset() {
    DistanceEstimator e(noSmoothing());
    e.update(widthAt(1.0f), 0);
    TEST_ASSERT_TRUE(e.markMissing().valid);   // 1
    TEST_ASSERT_TRUE(e.markMissing().valid);   // 2
    TEST_ASSERT_FALSE(e.markMissing().valid);  // 3 -> reset
    TEST_ASSERT_EQUAL(Proximity::None, e.reading().proximity);
}

void test_detection_after_miss_resets_miss_counter() {
    DistanceEstimator e(noSmoothing());
    e.update(widthAt(1.0f), 0);
    e.markMissing();
    e.markMissing();
    e.update(widthAt(1.0f), 100);
    TEST_ASSERT_TRUE(e.markMissing().valid);
    TEST_ASSERT_TRUE(e.markMissing().valid);
}

void test_zero_width_counts_as_miss() {
    DistanceEstimator e(noSmoothing());
    TEST_ASSERT_FALSE(e.update(0.0f, 0).valid);
}

void test_to_string() {
    TEST_ASSERT_EQUAL_STRING("near", vision::toString(Proximity::Near));
    TEST_ASSERT_EQUAL_STRING("medium", vision::toString(Proximity::Medium));
    TEST_ASSERT_EQUAL_STRING("far", vision::toString(Proximity::Far));
    TEST_ASSERT_EQUAL_STRING("none", vision::toString(Proximity::None));
    TEST_ASSERT_EQUAL_STRING("approaching", vision::toString(Trend::Approaching));
    TEST_ASSERT_EQUAL_STRING("receding", vision::toString(Trend::Receding));
    TEST_ASSERT_EQUAL_STRING("steady", vision::toString(Trend::Steady));
    TEST_ASSERT_EQUAL_STRING("unknown", vision::toString(Trend::Unknown));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_pinhole_distance);
    RUN_TEST(test_pinhole_rejects_invalid_input);
    RUN_TEST(test_calibration_round_trip);
    RUN_TEST(test_first_update_classifies_without_hysteresis);
    RUN_TEST(test_hysteresis_prevents_flicker);
    RUN_TEST(test_trend_approaching_and_receding);
    RUN_TEST(test_smoothing_moves_toward_raw);
    RUN_TEST(test_missing_frames_hold_then_reset);
    RUN_TEST(test_detection_after_miss_resets_miss_counter);
    RUN_TEST(test_zero_width_counts_as_miss);
    RUN_TEST(test_to_string);
    return UNITY_END();
}
