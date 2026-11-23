#include "MotionDetector.h"
#include "../../include/detection_settings.h"
#include <Arduino.h>
#include <string.h>

MotionDetector::MotionDetector() : prevFrame(nullptr), prevFrameSize(0) {
}

MotionDetector::~MotionDetector() {
    if (prevFrame) {
        free(prevFrame);
    }
}

// ======== MOTION DETECTION ========
bool MotionDetector::detectMotion(camera_fb_t* fbPrev, camera_fb_t* fbCurr) {
  if (!fbPrev || !fbCurr) {
    Serial.println("⚠️ detectMotion: One or both frame buffers are null!");
    return false;
  }

  if (!fbPrev->buf || !fbCurr->buf) {
    Serial.println("⚠️ detectMotion: Frame buffer data missing!");
    return false;
  }

  if (fbPrev->buf == fbCurr->buf) {
    Serial.println("⚠️ Previous and current images are identical");
    return false;
  }

  if (fbPrev->width != fbCurr->width || fbPrev->height != fbCurr->height) {
    Serial.printf("⚠️ detectMotion: Frame size mismatch (prev: %dx%d, curr: %dx%d)\n",
                  fbPrev->width, fbPrev->height,
                  fbCurr->width, fbCurr->height);
    return false;
  }

  // Check ROI boundaries
  if (ROI_X + ROI_W > fbCurr->width || ROI_Y + ROI_H > fbCurr->height) {
    Serial.printf("⚠️ detectMotion: ROI (%d,%d,%d,%d) out of bounds for frame %dx%d\n",
                  ROI_X, ROI_Y, ROI_W, ROI_H, fbCurr->width, fbCurr->height);
    return false;
  }

  float threshold = MOTION_THRESHOLD;
  uint8_t* prev = fbPrev->buf;
  uint8_t* curr = fbCurr->buf;

  int totalPixels = ROI_W * ROI_H;
  int diffPixels = 0;

  unsigned long tStart = millis();

  for (int y = 0; y < ROI_H; y++) {
    for (int x = 0; x < ROI_W; x++) {
      int i = (y + ROI_Y) * fbCurr->width + (x + ROI_X);
      int diff = abs(curr[i] - prev[i]);
      if (diff > 25) diffPixels++;
    }
  }

  unsigned long duration = millis() - tStart;
  float diffPercent = (diffPixels * 100.0) / totalPixels;

  // Serial.printf("[MotionDetect] ROI=(%d,%d,%d,%d) pixels=%d changed=%d (%.2f%%) time=%lums\n",
  //               ROI_X, ROI_Y, ROI_W, ROI_H,
  //               totalPixels, diffPixels, diffPercent, duration);

  // Optional: debug threshold sensitivity
  if (diffPercent > threshold) {
    Serial.printf("🚨 Motion detected! (%.2f%% > %.2f%%)\n", diffPercent, threshold);
    Serial.printf("Free heap: %u\n", esp_get_free_heap_size());
  }
  // else
  //   Serial.printf("🔹 No motion (threshold %.2f%% not reached)\n", threshold);

  return diffPercent > threshold;
}


bool MotionDetector::detectMotion_new(camera_fb_t *fb) {
    if (!fb || !fb->buf) {
        return false;
    }

    // If we don't have a previous frame, store this one and return
    if (!prevFrame || prevFrameSize != fb->len) {
        if (prevFrame) {
            free(prevFrame);
        }
        prevFrame = (uint8_t*)malloc(fb->len);
        if (prevFrame) {
            memcpy(prevFrame, fb->buf, fb->len);
            prevFrameSize = fb->len;
        }
        return false;
    }

    // Validate ROI against the current frame buffer size
    if ((settings.roi_x + settings.roi_w > fb->width) || (settings.roi_y + settings.roi_h > fb->height)) {
        Serial.println("ERROR: ROI is out of frame bounds!");
        return false;
    }

    long changedPixels = 0;
    int totalPixelsInROI = settings.roi_w * settings.roi_h;

    for (int y = settings.roi_y; y < settings.roi_y + settings.roi_h; y++) {
        for (int x = settings.roi_x; x < settings.roi_x + settings.roi_w; x++) {
            size_t index = y * fb->width + x;
            if (abs(fb->buf[index] - prevFrame[index]) > settings.pixelThreshold) {
                changedPixels++;
            }
        }
    }

    // Store the current frame for the next comparison
    memcpy(prevFrame, fb->buf, fb->len);

    if (totalPixelsInROI == 0) return false; // Avoid division by zero

    // Calculate the percentage of changed pixels within the ROI
    float changeRatio = (float)changedPixels / (float)totalPixelsInROI;
    float changePercentage = changeRatio * 100;

    if (changePercentage > settings.changePercent) {
        //Serial.printf("Change: %.2f%%, Threshold: %.2f%%\n", changePercentage, settings.changePercent);
        Serial.printf("Motion Detected! Change in ROI: %.2f%% (Threshold: %.2f%%)\n", changePercentage, settings.changePercent);
        return true;
    }

    return false;
}