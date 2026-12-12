/**
 * @file distance_estimator.h
 * @brief Monocular distance estimation and Near/Medium/Far zones.
 *
 * A single camera cannot measure depth directly. This module uses the
 * **pinhole camera model**: an object of known real width @f$W@f$ that spans
 * @f$w@f$ pixels on a sensor with focal length @f$f@f$ (in pixels) is at
 *
 * @f[ D = \frac{W \cdot f}{w} @f]
 *
 * The focal length is found once by calibration: put the object at a known
 * distance @f$D_0@f$, measure its pixel width @f$w_0@f$, then
 * @f$ f = w_0 \cdot D_0 / W @f$.
 *
 * Raw estimates are smoothed with an exponential moving average and sorted
 * into zones with hysteresis, so the zone does not flicker at a boundary.
 * The rate of change gives an approaching or receding trend.
 */
#pragma once

#include <cstdint>

namespace vision {

/** @brief Distance zone of the tracked object. */
enum class Proximity : uint8_t {
    None = 0,  ///< No object tracked.
    Far,       ///< Farther than DistanceConfig::farThresholdM.
    Medium,    ///< Between the near and far thresholds.
    Near,      ///< Closer than DistanceConfig::nearThresholdM.
};

/** @brief Direction of motion relative to the camera. */
enum class Trend : uint8_t {
    Unknown = 0,  ///< Not enough samples yet.
    Approaching,  ///< Distance is decreasing.
    Steady,       ///< Distance is roughly constant.
    Receding,     ///< Distance is increasing.
};

/**
 * @param proximity Value to convert.
 * @return Lower-case, human-readable name (e.g. "near").
 */
const char* toString(Proximity proximity);

/**
 * @param trend Value to convert.
 * @return Lower-case, human-readable name (e.g. "approaching").
 */
const char* toString(Trend trend);

/** @brief Parameters of the DistanceEstimator. */
struct DistanceConfig {
    /**
     * Focal length in pixels, measured at the resolution of the boxes passed to
     * DistanceEstimator::update(). Default: about 500 px for the stock OV2640 lens at 640 px width.
     */
    float focalLengthPx = 500.0f;
    float objectWidthM = 0.30f;         ///< Assumed real width of the tracked object (metres).
    float nearThresholdM = 0.60f;       ///< Below this the object is Proximity::Near.
    float farThresholdM = 1.50f;        ///< Above this the object is Proximity::Far.
    float hysteresisM = 0.08f;          ///< Margin that must be crossed to change zone.
    float smoothingAlpha = 0.35f;       ///< EMA weight of new samples (0-1]; 1 = no smoothing.
    float trendDeadbandMps = 0.10f;     ///< |velocity| below this is reported as Trend::Steady.
    uint8_t lostFramesBeforeReset = 5;  ///< Consecutive misses before tracking resets.
};

/** @brief Result of one DistanceEstimator update. */
struct DistanceReading {
    bool valid = false;                     ///< `true` if an object is currently tracked.
    float rawDistanceM = 0.0f;              ///< Unsmoothed pinhole estimate of the last sample.
    float distanceM = 0.0f;                 ///< Smoothed distance estimate.
    float velocityMps = 0.0f;               ///< Smoothed radial velocity (positive = moving away).
    Proximity proximity = Proximity::None;  ///< Zone, with hysteresis.
    Trend trend = Trend::Unknown;           ///< Approaching, receding or steady.
};

/**
 * @brief Converts the pixel width of the tracked object into a distance reading.
 *
 * @note Not thread-safe. Call it from a single task.
 */
class DistanceEstimator {
public:
    /** @param config Initial configuration. */
    explicit DistanceEstimator(const DistanceConfig& config = DistanceConfig());

    /**
     * @brief Pinhole-model distance.
     * @param focalLengthPx Focal length in pixels.
     * @param realWidthM    Real width of the object in metres.
     * @param pixelWidth    Apparent width of the object in pixels.
     * @return Distance in metres, or a negative value if any argument is not positive.
     */
    static float pinholeDistance(float focalLengthPx, float realWidthM, float pixelWidth);

    /**
     * @brief Computes the focal length from a calibration measurement.
     * @param pixelWidth     Measured pixel width of the reference object.
     * @param knownDistanceM True distance from the camera to the object (metres).
     * @param realWidthM     True width of the object (metres).
     * @return Focal length in pixels, or a negative value if any argument is not positive.
     */
    static float focalFromCalibration(float pixelWidth, float knownDistanceM, float realWidthM);

    /**
     * @brief Feeds a new observation of the tracked object.
     * @param pixelWidth  Apparent width of the object in pixels (0 is treated as a miss).
     * @param timestampMs Monotonic timestamp of the frame in milliseconds.
     * @return The updated reading.
     */
    DistanceReading update(float pixelWidth, uint32_t timestampMs);

    /**
     * @brief Reports that the object was not seen in the current frame.
     *
     * The last reading is kept for DistanceConfig::lostFramesBeforeReset frames
     * to ride out short detection drop-outs, then tracking resets.
     *
     * @return The updated reading (valid == false once tracking has reset).
     */
    DistanceReading markMissing();

    /** @brief Clears all tracking state. */
    void reset();

    /**
     * @brief Replaces the configuration. Takes effect on the next update.
     * @param config New configuration.
     */
    void setConfig(const DistanceConfig& config) { config_ = config; }

    /** @return The active configuration. */
    const DistanceConfig& config() const { return config_; }

    /** @return The most recent reading. */
    const DistanceReading& reading() const { return reading_; }

    /**
     * @brief Classifies a distance into a zone, applying hysteresis around @p current.
     * @param distanceM Distance in metres.
     * @param current   Zone the object is currently in.
     * @param config    Thresholds to use.
     * @return The new zone.
     */
    static Proximity classify(float distanceM, Proximity current, const DistanceConfig& config);

private:
    DistanceConfig config_;
    DistanceReading reading_;
    uint32_t lastTimestampMs_ = 0;
    uint8_t missedFrames_ = 0;
    bool hasVelocity_ = false;
};

}  // namespace vision
