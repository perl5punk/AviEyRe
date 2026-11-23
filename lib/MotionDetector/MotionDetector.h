#ifndef MOTION_DETECTOR_H
#define MOTION_DETECTOR_H

#include "esp_camera.h"

struct MotionSettings {
    int pixelThreshold = 25;
    float changePercent = 1.0;
    int roi_x = 0;
    int roi_y = 0;
    int roi_w = 160;
    int roi_h = 120;
};

class MotionDetector {
public:
    MotionDetector();
    ~MotionDetector();

    bool detectMotion_new(camera_fb_t *fb);
    bool detectMotion(camera_fb_t* fbPrev, camera_fb_t* fbCurr);
    MotionSettings settings;

private:
    uint8_t* prevFrame;
    size_t prevFrameSize;
};

#endif //MOTION_DETECTOR_H