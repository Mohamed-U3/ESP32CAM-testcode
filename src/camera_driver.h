/**
 * @file camera_driver.h
 * @brief OV2640 initialisation for the AI-Thinker ESP32-CAM.
 */
#pragma once

#include <esp_camera.h>

/**
 * @brief Thin wrapper around the esp32-camera driver.
 */
class CameraDriver {
public:
    /**
     * @brief Initialises the sensor in JPEG mode.
     *
     * With PSRAM: VGA (640x480) and two frame buffers.
     * Without PSRAM: QVGA (320x240) and one buffer in DRAM.
     *
     * @return `ESP_OK` on success, otherwise the driver error code.
     */
    static esp_err_t begin();

    /** @return Width of the configured frame size in pixels. */
    static uint16_t frameWidth();

    /** @return Height of the configured frame size in pixels. */
    static uint16_t frameHeight();

    /**
     * @brief Turns the white flash LED on or off.
     * @param on `true` to switch the LED on.
     */
    static void setFlash(bool on);

private:
    static framesize_t frameSize_;
};
