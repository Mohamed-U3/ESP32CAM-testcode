/**
 * @file motion_detector.cpp
 * @brief Implementation of vision::MotionDetector.
 */
#include "motion_detector.h"

#include <algorithm>

namespace vision {

namespace {
constexpr uint8_t kForeground = 255;
constexpr uint8_t kBackground = 0;
constexpr uint16_t kNoBlob = 0xFFFF;
}  // namespace

MotionDetector::MotionDetector(const MotionDetectorConfig& config) : config_(config) {}

bool MotionDetector::begin(uint16_t width, uint16_t height) {
    const uint32_t pixels = static_cast<uint32_t>(width) * height;
    if (pixels == 0 || pixels > kMaxPixels) {
        return false;
    }
    width_ = width;
    height_ = height;
    background_.assign(pixels, 0);
    mask_.assign(pixels, kBackground);
    scratch_.assign(pixels, kBackground);
    labels_.assign(pixels, 0);
    // Worst case: every other pixel opens a new label. Reserve so that
    // per-frame processing never allocates.
    parent_.reserve(pixels / 2 + 2);
    rootToBlob_.reserve(pixels / 2 + 2);
    blobs_.reserve(64);
    reset();
    return true;
}

void MotionDetector::reset() {
    primed_ = false;
    lastForegroundRatio_ = 0.0f;
    std::fill(mask_.begin(), mask_.end(), kBackground);
}

size_t MotionDetector::process(const uint8_t* gray, BoundingBox* out, size_t maxOut) {
    if (gray == nullptr || width_ == 0) {
        return 0;
    }
    if (!primed_) {
        primeBackground(gray);
        return 0;
    }

    const uint32_t pixels = static_cast<uint32_t>(width_) * height_;
    const uint32_t foreground = buildMask(gray);
    lastForegroundRatio_ = static_cast<float>(foreground) / static_cast<float>(pixels);

    if (lastForegroundRatio_ > config_.globalChangeRatio) {
        // Global illumination change or camera motion: start over from this frame.
        primeBackground(gray);
        std::fill(mask_.begin(), mask_.end(), kBackground);
        return 0;
    }

    updateBackground(gray);
    if (foreground == 0 || out == nullptr || maxOut == 0) {
        return 0;
    }
    if (config_.dilate) {
        dilateMask();
    }
    return labelAndExtract(out, maxOut);
}

void MotionDetector::primeBackground(const uint8_t* gray) {
    const uint32_t pixels = static_cast<uint32_t>(width_) * height_;
    for (uint32_t i = 0; i < pixels; ++i) {
        background_[i] = static_cast<uint16_t>(gray[i] << 8);
    }
    primed_ = true;
}

uint32_t MotionDetector::buildMask(const uint8_t* gray) {
    const uint32_t pixels = static_cast<uint32_t>(width_) * height_;
    const int threshold = config_.diffThreshold;
    uint32_t foreground = 0;
    for (uint32_t i = 0; i < pixels; ++i) {
        const int diff = static_cast<int>(gray[i]) - static_cast<int>(background_[i] >> 8);
        const bool isForeground = (diff > threshold) || (diff < -threshold);
        mask_[i] = isForeground ? kForeground : kBackground;
        foreground += isForeground ? 1U : 0U;
    }
    return foreground;
}

void MotionDetector::updateBackground(const uint8_t* gray) {
    const uint32_t pixels = static_cast<uint32_t>(width_) * height_;
    const uint8_t bgShift = config_.backgroundLearnShift;
    const uint8_t fgShift = config_.foregroundLearnShift;
    for (uint32_t i = 0; i < pixels; ++i) {
        const int32_t target = static_cast<int32_t>(gray[i]) << 8;
        const int32_t current = background_[i];
        const uint8_t shift = (mask_[i] == kForeground) ? fgShift : bgShift;
        int32_t delta = (target - current) >> shift;
        if (delta == 0 && target != current) {
            delta = (target > current) ? 1 : -1;  // guarantee convergence
        }
        background_[i] = static_cast<uint16_t>(current + delta);
    }
}

void MotionDetector::dilateMask() {
    const int w = width_;
    const int h = height_;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t value = kBackground;
            for (int dy = -1; dy <= 1 && value == kBackground; ++dy) {
                const int yy = y + dy;
                if (yy < 0 || yy >= h) continue;
                for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = x + dx;
                    if (xx < 0 || xx >= w) continue;
                    if (mask_[yy * w + xx] == kForeground) {
                        value = kForeground;
                        break;
                    }
                }
            }
            scratch_[y * w + x] = value;
        }
    }
    mask_.swap(scratch_);
}

uint16_t MotionDetector::findRoot(uint16_t label) {
    while (parent_[label] != label) {
        parent_[label] = parent_[parent_[label]];  // path halving
        label = parent_[label];
    }
    return label;
}

void MotionDetector::unite(uint16_t a, uint16_t b) {
    const uint16_t ra = findRoot(a);
    const uint16_t rb = findRoot(b);
    if (ra == rb) return;
    // Keep the smaller label as root so roots stay stable.
    if (ra < rb) {
        parent_[rb] = ra;
    } else {
        parent_[ra] = rb;
    }
}

size_t MotionDetector::labelAndExtract(BoundingBox* out, size_t maxOut) {
    const int w = width_;
    const int h = height_;
    parent_.clear();
    parent_.push_back(0);  // label 0 = background
    uint16_t nextLabel = 1;

    // Pass 1: provisional labels, recording equivalences.
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int idx = y * w + x;
            if (mask_[idx] != kForeground) {
                labels_[idx] = 0;
                continue;
            }
            // Already-visited neighbours in 8-connectivity: W, NW, N, NE.
            uint16_t neighbours[4];
            int count = 0;
            if (x > 0 && labels_[idx - 1]) neighbours[count++] = labels_[idx - 1];
            if (y > 0) {
                const int up = idx - w;
                if (x > 0 && labels_[up - 1]) neighbours[count++] = labels_[up - 1];
                if (labels_[up]) neighbours[count++] = labels_[up];
                if (x + 1 < w && labels_[up + 1]) neighbours[count++] = labels_[up + 1];
            }
            if (count == 0) {
                parent_.push_back(nextLabel);
                labels_[idx] = nextLabel++;
                continue;
            }
            uint16_t smallest = neighbours[0];
            for (int i = 1; i < count; ++i) smallest = std::min(smallest, neighbours[i]);
            labels_[idx] = smallest;
            for (int i = 0; i < count; ++i) unite(smallest, neighbours[i]);
        }
    }

    // Pass 2: resolve roots and accumulate bounding boxes.
    rootToBlob_.assign(nextLabel, kNoBlob);
    blobs_.clear();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint16_t label = labels_[y * w + x];
            if (label == 0) continue;
            const uint16_t root = findRoot(label);
            uint16_t blobIndex = rootToBlob_[root];
            if (blobIndex == kNoBlob) {
                blobIndex = static_cast<uint16_t>(blobs_.size());
                rootToBlob_[root] = blobIndex;
                const auto ux = static_cast<uint16_t>(x);
                const auto uy = static_cast<uint16_t>(y);
                blobs_.push_back(Blob{ux, uy, ux, uy, 0});
            }
            Blob& b = blobs_[blobIndex];
            b.minX = std::min<uint16_t>(b.minX, static_cast<uint16_t>(x));
            b.maxX = std::max<uint16_t>(b.maxX, static_cast<uint16_t>(x));
            b.minY = std::min<uint16_t>(b.minY, static_cast<uint16_t>(y));
            b.maxY = std::max<uint16_t>(b.maxY, static_cast<uint16_t>(y));
            ++b.count;
        }
    }

    // Drop noise and keep the largest objects first.
    blobs_.erase(std::remove_if(blobs_.begin(), blobs_.end(),
                                [this](const Blob& b) { return b.count < config_.minBlobPixels; }),
                 blobs_.end());
    std::sort(blobs_.begin(), blobs_.end(),
              [](const Blob& a, const Blob& b) { return a.count > b.count; });

    const size_t n = std::min(maxOut, blobs_.size());
    for (size_t i = 0; i < n; ++i) {
        Blob b = blobs_[i];
        if (config_.dilate) {
            // Dilation grows each blob by one pixel on every side that is not
            // at the image border. Undo it so box sizes, and with them the
            // distance estimates, stay unbiased.
            if (b.minX > 0 && b.maxX - b.minX >= 2) ++b.minX;
            if (b.maxX + 1 < w && b.maxX - b.minX >= 2) --b.maxX;
            if (b.minY > 0 && b.maxY - b.minY >= 2) ++b.minY;
            if (b.maxY + 1 < h && b.maxY - b.minY >= 2) --b.maxY;
        }
        out[i].x = b.minX;
        out[i].y = b.minY;
        out[i].width = static_cast<uint16_t>(b.maxX - b.minX + 1);
        out[i].height = static_cast<uint16_t>(b.maxY - b.minY + 1);
        out[i].pixelCount = b.count;
    }
    return n;
}

}  // namespace vision
