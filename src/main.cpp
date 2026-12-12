/**
 * @file main.cpp
 * @brief Application entry point: boots the subsystems and drives the status LED.
 *
 * Boot sequence:
 *  1. Load the persisted settings (SettingsStore).
 *  2. Initialise the OV2640 camera (CameraDriver).
 *  3. Join Wi-Fi, or start the fallback access point (WifiManager).
 *  4. Start the vision task (VisionPipeline).
 *  5. Start the HTTP servers (HttpServer).
 *
 * The Arduino loop() then only drives the red status LED:
 * steady while an object is Near, a short blink every 2 s otherwise.
 */
#include <Arduino.h>

#include "app_config.h"
#include "camera_driver.h"
#include "http_server.h"
#include "settings_store.h"
#include "vision_pipeline.h"
#include "wifi_manager.h"

namespace {

VisionPipeline gPipeline;
HttpServer gServer(gPipeline);

/** Sets the active-LOW status LED. */
void setStatusLed(bool on) {
    digitalWrite(config::kPinStatusLed, on ? LOW : HIGH);
}

/** Blinks the status LED forever to signal a fatal error, then reboots. */
[[noreturn]] void fail(const char* reason) {
    Serial.printf("[fatal] %s - restarting in 10 s\n", reason);
    for (int i = 0; i < 50; ++i) {
        setStatusLed(i % 2 == 0);
        delay(200);
    }
    ESP.restart();
    for (;;) {
    }
}

}  // namespace

/** @brief Arduino entry point: initialises all subsystems once at boot. */
void setup() {
    Serial.begin(115200);
    pinMode(config::kPinStatusLed, OUTPUT);
    setStatusLed(true);

    Serial.printf("\n=== ESP32-CAM Object & Distance Detector v%s (%s) ===\n", APP_VERSION,
                  APP_GIT_REV);
    Serial.printf("[sys] PSRAM: %s, free heap %u bytes\n", psramFound() ? "yes" : "NO",
                  static_cast<unsigned>(ESP.getFreeHeap()));

    const AppSettings settings = SettingsStore::load();

    const esp_err_t camErr = CameraDriver::begin();
    if (camErr != ESP_OK) {
        Serial.printf("[cam] init failed: 0x%x (%s)\n", camErr, esp_err_to_name(camErr));
        fail("camera initialisation failed");
    }
    Serial.printf("[cam] ready, %ux%u JPEG\n", CameraDriver::frameWidth(),
                  CameraDriver::frameHeight());

    WifiManager::begin();

    if (!gPipeline.begin(settings)) fail("vision pipeline failed to start");
    if (!gServer.begin()) fail("HTTP server failed to start");

    const String ip = WifiManager::localIp().toString();
    Serial.printf("[http] UI:     http://%s/\n", ip.c_str());
    Serial.printf("[http] stream: http://%s:%u/stream\n", ip.c_str(), config::kStreamPort);
    setStatusLed(false);
}

/** @brief Arduino main loop: drives the status LED and logs a summary once per second. */
void loop() {
    WifiManager::loop();  // captive-portal DNS and deferred restarts
    static uint32_t lastLogMs = 0;
    const PipelineSnapshot snap = gPipeline.snapshot();
    const bool alertEnabled = gPipeline.settings().alertLed;
    const bool isNear = snap.primary.valid && snap.primary.proximity == vision::Proximity::Near;

    if (alertEnabled && isNear) {
        setStatusLed(true);
    } else {
        setStatusLed((millis() % 2000) < 60);  // heartbeat
    }

    if (millis() - lastLogMs >= 1000) {
        lastLogMs = millis();
        if (snap.primary.valid) {
            Serial.printf("[vision] %.1f fps | %u obj | %.2f m (%s, %s)\n", snap.fps,
                          snap.objectCount, snap.primary.distanceM,
                          vision::toString(snap.primary.proximity),
                          vision::toString(snap.primary.trend));
        } else {
            Serial.printf("[vision] %.1f fps | %u obj | no target\n", snap.fps, snap.objectCount);
        }
    }
    delay(20);
}
