/**
 * @file distance_estimator.cpp
 * @brief Implementation of vision::DistanceEstimator.
 */
#include "distance_estimator.h"

namespace vision {

const char* toString(Proximity proximity) {
    switch (proximity) {
        case Proximity::Far:
            return "far";
        case Proximity::Medium:
            return "medium";
        case Proximity::Near:
            return "near";
        case Proximity::None:
        default:
            return "none";
    }
}

const char* toString(Trend trend) {
    switch (trend) {
        case Trend::Approaching:
            return "approaching";
        case Trend::Steady:
            return "steady";
        case Trend::Receding:
            return "receding";
        case Trend::Unknown:
        default:
            return "unknown";
    }
}

DistanceEstimator::DistanceEstimator(const DistanceConfig& config) : config_(config) {}

float DistanceEstimator::pinholeDistance(float focalLengthPx, float realWidthM, float pixelWidth) {
    if (focalLengthPx <= 0.0f || realWidthM <= 0.0f || pixelWidth <= 0.0f) {
        return -1.0f;
    }
    return (realWidthM * focalLengthPx) / pixelWidth;
}

float DistanceEstimator::focalFromCalibration(float pixelWidth, float knownDistanceM,
                                              float realWidthM) {
    if (pixelWidth <= 0.0f || knownDistanceM <= 0.0f || realWidthM <= 0.0f) {
        return -1.0f;
    }
    return (pixelWidth * knownDistanceM) / realWidthM;
}

Proximity DistanceEstimator::classify(float distanceM, Proximity current,
                                      const DistanceConfig& config) {
    const float nearT = config.nearThresholdM;
    const float farT = config.farThresholdM;
    const float h = config.hysteresisM;

    switch (current) {
        case Proximity::Near:
            if (distanceM <= nearT + h) return Proximity::Near;
            return (distanceM > farT + h) ? Proximity::Far : Proximity::Medium;
        case Proximity::Far:
            if (distanceM >= farT - h) return Proximity::Far;
            return (distanceM < nearT - h) ? Proximity::Near : Proximity::Medium;
        case Proximity::Medium:
            if (distanceM < nearT - h) return Proximity::Near;
            if (distanceM > farT + h) return Proximity::Far;
            return Proximity::Medium;
        case Proximity::None:
        default:
            if (distanceM < nearT) return Proximity::Near;
            if (distanceM > farT) return Proximity::Far;
            return Proximity::Medium;
    }
}

DistanceReading DistanceEstimator::update(float pixelWidth, uint32_t timestampMs) {
    const float raw = pinholeDistance(config_.focalLengthPx, config_.objectWidthM, pixelWidth);
    if (raw < 0.0f) {
        return markMissing();
    }
    missedFrames_ = 0;

    if (!reading_.valid) {
        reading_.valid = true;
        reading_.rawDistanceM = raw;
        reading_.distanceM = raw;
        reading_.velocityMps = 0.0f;
        reading_.proximity = classify(raw, Proximity::None, config_);
        reading_.trend = Trend::Unknown;
        lastTimestampMs_ = timestampMs;
        hasVelocity_ = false;
        return reading_;
    }

    float alpha = config_.smoothingAlpha;
    if (alpha <= 0.0f || alpha > 1.0f) alpha = 1.0f;

    const float previous = reading_.distanceM;
    const float smoothed = previous + alpha * (raw - previous);
    const float dt = static_cast<float>(timestampMs - lastTimestampMs_) / 1000.0f;

    if (dt > 0.0f) {
        const float instantVelocity = (smoothed - previous) / dt;
        reading_.velocityMps =
            hasVelocity_ ? reading_.velocityMps + alpha * (instantVelocity - reading_.velocityMps)
                         : instantVelocity;
        hasVelocity_ = true;
        lastTimestampMs_ = timestampMs;
    }

    reading_.rawDistanceM = raw;
    reading_.distanceM = smoothed;
    reading_.proximity = classify(smoothed, reading_.proximity, config_);
    if (hasVelocity_) {
        if (reading_.velocityMps < -config_.trendDeadbandMps) {
            reading_.trend = Trend::Approaching;
        } else if (reading_.velocityMps > config_.trendDeadbandMps) {
            reading_.trend = Trend::Receding;
        } else {
            reading_.trend = Trend::Steady;
        }
    }
    return reading_;
}

DistanceReading DistanceEstimator::markMissing() {
    if (!reading_.valid) {
        return reading_;
    }
    ++missedFrames_;
    if (missedFrames_ >= config_.lostFramesBeforeReset) {
        reset();
    }
    return reading_;
}

void DistanceEstimator::reset() {
    reading_ = DistanceReading();
    lastTimestampMs_ = 0;
    missedFrames_ = 0;
    hasVelocity_ = false;
}

}  // namespace vision
