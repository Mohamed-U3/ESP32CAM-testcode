/**
 * @file camera_driver.cpp
 * @brief Implementation of CameraDriver.
 */
#include "camera_driver.h"

#include <Arduino.h>

#include "app_config.h"

framesize_t CameraDriver::frameSize_ = FRAMESIZE_VGA;

esp_err_t CameraDriver::begin() {
    camera_config_t cfg = {};
    cfg.pin_pwdn = config::kPinPwdn;
    cfg.pin_reset = config::kPinReset;
    cfg.pin_xclk = config::kPinXclk;
    cfg.pin_sccb_sda = config::kPinSiod;
    cfg.pin_sccb_scl = config::kPinSioc;
    cfg.pin_d7 = config::kPinD7;
    cfg.pin_d6 = config::kPinD6;
    cfg.pin_d5 = config::kPinD5;
    cfg.pin_d4 = config::kPinD4;
    cfg.pin_d3 = config::kPinD3;
    cfg.pin_d2 = config::kPinD2;
    cfg.pin_d1 = config::kPinD1;
    cfg.pin_d0 = config::kPinD0;
    cfg.pin_vsync = config::kPinVsync;
    cfg.pin_href = config::kPinHref;
    cfg.pin_pclk = config::kPinPclk;
    cfg.xclk_freq_hz = config::kXclkFreqHz;
    cfg.ledc_timer = LEDC_TIMER_0;
    cfg.ledc_channel = LEDC_CHANNEL_0;
    cfg.pixel_format = PIXFORMAT_JPEG;
    cfg.jpeg_quality = config::kJpegQuality;
    cfg.grab_mode = CAMERA_GRAB_LATEST;

    if (psramFound()) {
        frameSize_ = FRAMESIZE_VGA;
        cfg.fb_count = 2;
        cfg.fb_location = CAMERA_FB_IN_PSRAM;
    } else {
        frameSize_ = FRAMESIZE_QVGA;
        cfg.fb_count = 1;
        cfg.fb_location = CAMERA_FB_IN_DRAM;
        cfg.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    }
    cfg.frame_size = frameSize_;

    const esp_err_t err = esp_camera_init(&cfg);
    if (err != ESP_OK) {
        return err;
    }

    sensor_t* sensor = esp_camera_sensor_get();
    if (sensor != nullptr) {
        // A slightly higher exposure ceiling and lens correction help
        // indoor scenes. Auto white balance and exposure stay enabled.
        sensor->set_lenc(sensor, 1);
        sensor->set_gain_ctrl(sensor, 1);
        sensor->set_exposure_ctrl(sensor, 1);
        sensor->set_whitebal(sensor, 1);
    }

    pinMode(config::kPinFlashLed, OUTPUT);
    setFlash(false);
    return ESP_OK;
}

uint16_t CameraDriver::frameWidth() {
    return frameSize_ == FRAMESIZE_VGA ? 640 : 320;
}

uint16_t CameraDriver::frameHeight() {
    return frameSize_ == FRAMESIZE_VGA ? 480 : 240;
}

void CameraDriver::setFlash(bool on) {
    digitalWrite(config::kPinFlashLed, on ? HIGH : LOW);
}
