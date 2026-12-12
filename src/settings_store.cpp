/**
 * @file settings_store.cpp
 * @brief Implementation of SettingsStore using the Arduino Preferences API.
 */
#include "settings_store.h"

#include <Preferences.h>

#include <algorithm>

namespace {
constexpr const char* kNamespace = "objdist";

template <typename T>
T clampValue(T value, T low, T high) {
    return std::max(low, std::min(value, high));
}
}  // namespace

void AppSettings::sanitize() {
    detector.diffThreshold = clampValue<uint8_t>(detector.diffThreshold, 5, 120);
    detector.backgroundLearnShift = clampValue<uint8_t>(detector.backgroundLearnShift, 1, 8);
    detector.foregroundLearnShift = clampValue<uint8_t>(detector.foregroundLearnShift, 1, 12);
    detector.minBlobPixels = clampValue<uint16_t>(detector.minBlobPixels, 1, 2000);
    detector.globalChangeRatio = clampValue(detector.globalChangeRatio, 0.2f, 1.0f);

    distance.focalLengthPx = clampValue(distance.focalLengthPx, 50.0f, 5000.0f);
    distance.objectWidthM = clampValue(distance.objectWidthM, 0.01f, 10.0f);
    distance.nearThresholdM = clampValue(distance.nearThresholdM, 0.05f, 20.0f);
    distance.farThresholdM =
        clampValue(distance.farThresholdM, distance.nearThresholdM + 0.05f, 50.0f);
    distance.hysteresisM = clampValue(distance.hysteresisM, 0.0f, 1.0f);
    distance.smoothingAlpha = clampValue(distance.smoothingAlpha, 0.05f, 1.0f);
    distance.trendDeadbandMps = clampValue(distance.trendDeadbandMps, 0.0f, 5.0f);
    distance.lostFramesBeforeReset = clampValue<uint8_t>(distance.lostFramesBeforeReset, 1, 60);
}

AppSettings SettingsStore::load() {
    AppSettings s;
    Preferences prefs;
    if (prefs.begin(kNamespace, /*readOnly=*/true)) {
        s.detector.diffThreshold = prefs.getUChar("diff", s.detector.diffThreshold);
        s.detector.backgroundLearnShift =
            prefs.getUChar("bgShift", s.detector.backgroundLearnShift);
        s.detector.minBlobPixels = prefs.getUShort("minPix", s.detector.minBlobPixels);
        s.distance.focalLengthPx = prefs.getFloat("focal", s.distance.focalLengthPx);
        s.distance.objectWidthM = prefs.getFloat("objW", s.distance.objectWidthM);
        s.distance.nearThresholdM = prefs.getFloat("near", s.distance.nearThresholdM);
        s.distance.farThresholdM = prefs.getFloat("far", s.distance.farThresholdM);
        s.distance.hysteresisM = prefs.getFloat("hyst", s.distance.hysteresisM);
        s.distance.smoothingAlpha = prefs.getFloat("alpha", s.distance.smoothingAlpha);
        s.alertLed = prefs.getBool("alertLed", s.alertLed);
        prefs.end();
    }
    s.sanitize();
    return s;
}

bool SettingsStore::save(const AppSettings& s) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, /*readOnly=*/false)) {
        return false;
    }
    bool ok = true;
    ok &= prefs.putUChar("diff", s.detector.diffThreshold) > 0;
    ok &= prefs.putUChar("bgShift", s.detector.backgroundLearnShift) > 0;
    ok &= prefs.putUShort("minPix", s.detector.minBlobPixels) > 0;
    ok &= prefs.putFloat("focal", s.distance.focalLengthPx) > 0;
    ok &= prefs.putFloat("objW", s.distance.objectWidthM) > 0;
    ok &= prefs.putFloat("near", s.distance.nearThresholdM) > 0;
    ok &= prefs.putFloat("far", s.distance.farThresholdM) > 0;
    ok &= prefs.putFloat("hyst", s.distance.hysteresisM) > 0;
    ok &= prefs.putFloat("alpha", s.distance.smoothingAlpha) > 0;
    ok &= prefs.putBool("alertLed", s.alertLed) > 0;
    prefs.end();
    return ok;
}

bool SettingsStore::clear() {
    Preferences prefs;
    if (!prefs.begin(kNamespace, /*readOnly=*/false)) {
        return false;
    }
    const bool ok = prefs.clear();
    prefs.end();
    return ok;
}
