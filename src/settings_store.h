/**
 * @file settings_store.h
 * @brief Runtime settings and their persistence in NVS flash.
 */
#pragma once

#include "distance_estimator.h"
#include "motion_detector.h"

/**
 * @brief All user-tunable runtime settings.
 */
struct AppSettings {
    vision::MotionDetectorConfig detector;  ///< Object detector parameters.
    vision::DistanceConfig distance;        ///< Distance estimation parameters.
    bool alertLed = true;                   ///< Light the red LED while an object is Near.

    /**
     * @brief Clamps every field to a safe range.
     *
     * Call this after applying user input so invalid values cannot reach the pipeline.
     */
    void sanitize();
};

/**
 * @brief Loads and saves AppSettings in the ESP32 NVS (Preferences) partition.
 */
class SettingsStore {
public:
    /**
     * @brief Loads settings from NVS. Missing keys keep their factory defaults.
     * @return The loaded, sanitised settings.
     */
    static AppSettings load();

    /**
     * @brief Saves settings to NVS.
     * @param settings Settings to store.
     * @return `true` on success.
     */
    static bool save(const AppSettings& settings);

    /**
     * @brief Erases the stored settings, restoring factory defaults on next load().
     * @return `true` on success.
     */
    static bool clear();
};
