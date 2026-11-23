#ifndef APP_WEB_SERVER_H
#define APP_WEB_SERVER_H

#include <Arduino.h>
#include "MotionDetector.h"

class AppWebServer {
public:
    AppWebServer();
    void begin(MotionSettings* settings);

private:
    MotionSettings* _settings;
};

#endif //APP_WEB_SERVER_H