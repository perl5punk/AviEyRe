//#define CAMERA_MODEL_FREENOVE_ESP32_S3_WROOM
#define CAMERA_MODEL_ESP32S3_EYE // Has PSRAM

#include "esp_camera.h"
#include "camera_pins.h"
#include "detection_settings.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include "LittleFS.h"
#include <MotionDetector.h>
#include <AppWebServer.h>
//#include "sd_helpers.h"

#include "FS.h"
#include "SD_MMC.h"     // or "SD.h" if using SPI mode

#include "img_converters.h"
#include "fb_gfx.h"
#include "sdkconfig.h"

// Replace with your network credentials
const char* ssid = "CenturyLink7558";
const char* password = "cutydvhx3fh2wu";

// Image Processing and Archiving API
const char* serverUrl = "http://YOUR_RASPBERRYPI_IP:8000/upload";


// Capture an image every N milliseconds, regardless of motion
const unsigned long PERIODIC_CAPTURE_INTERVAL = 30000; // 30 seconds   300000; // 5 minutes


#define UPLOAD_ENABLED false


#define SPECIAL_EFFECT_NONE 0       // None
#define SPECIAL_EFFECT_NEGATIVE 1   // Negative
#define SPECIAL_EFFECT_GRAYSCALE 2  // Grayscale
#define SPECIAL_EFFECT_RED 3        // None
#define SPECIAL_EFFECT_GREEN 4      // None
#define SPECIAL_EFFECT_BLUE 5       // None
#define SPECIAL_EFFECT_SEPIA 6      // None

MotionDetector motionDetector;
AppWebServer webServer;

const int MAX_IMAGES = 10;
int image_index = 0;
unsigned long lastPeriodicCaptureTime = 0;
bool motionDetected = false;
bool psRamEnabled = false;

void setup() {
    Serial.begin(115200);
    Serial.println("Starting up...");

    // Connect to Wi-Fi
    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println("\nWiFi connected");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    camera_config_t config;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.frame_size = FRAMESIZE_QVGA; // Use QVGA for better base quality
    config.pixel_format = PIXFORMAT_JPEG; // Use JPEG as base, and set effect for grayscale
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.jpeg_quality = 12;
    config.fb_count = 1;

    // If PSRAM is found, use a larger buffer for better performance
    if (psramFound()) {
        psRamEnabled = true;
        config.jpeg_quality = 10;
        config.fb_count = 2; // if using PSRAM it needs to be set to 2
        config.grab_mode = CAMERA_GRAB_LATEST;
        Serial.println("PSRAM found, using larger frame buffer.");
    } else {
        config.frame_size = FRAMESIZE_QVGA;
        config.fb_location = CAMERA_FB_IN_DRAM;
        Serial.println("No PSRAM, using DRAM.");
    }

    Serial.printf("Camera config set, running init...");

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        Serial.printf("Camera init failed with error 0x%x", err);
        return;
    }

    Serial.println("Done");
    Serial.println("Setting Effect to Grayscale for motion detection");

    sensor_t *s = esp_camera_sensor_get();
    if (s == nullptr) {
        Serial.println("Camera sensor handle invalid!");
    }
    s->set_special_effect(s, SPECIAL_EFFECT_GRAYSCALE);

    Serial.println("Updating Camera Orientation");
#if defined(CAMERA_MODEL_ESP32S3_EYE)
    s->set_vflip(s, 1);
#endif

    Serial.println("Camera ready!");
    Serial.printf("Free heap: %u\n", esp_get_free_heap_size());

    // Initialize LittleFS
    if (!LittleFS.begin(true)) {
        Serial.println("An Error has occurred while mounting LittleFS");
        return;
    }

    // Start the web server and pass the motion detector settings
    webServer.begin(&motionDetector.settings);

    lastPeriodicCaptureTime = millis();
}


// ======== IMAGE UPLOAD WITH OPTIONAL BOX ========
void captureAndSendImageJPEG(bool drawBox) {
    sensor_t *s = esp_camera_sensor_get();
    s->set_special_effect(s, SPECIAL_EFFECT_NONE);
    s->set_pixformat(s, PIXFORMAT_JPEG);
    s->set_framesize(s, FRAMESIZE_SVGA);

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        Serial.println("JPEG capture failed");
        return;
    }

    // Optionally draw bounding box overlay
    if (drawBox && SHOW_BOUNDING_BOX) {
        uint8_t* bmpBuf = nullptr;
        size_t bmpLen = 0;

        // Convert JPEG → RGB888 → draw box → JPEG
        camera_fb_t tempFb = *fb;
        if (frame2bmp(fb, &bmpBuf, &bmpLen) == ESP_OK) {
            fb_data_t fbData;
            fbData.width = tempFb.width;
            fbData.height = tempFb.height;
            fbData.data = tempFb.buf;
            fbData.bytes_per_pixel = 3;
            fbData.data = bmpBuf;          // BMP buffer
            fbData.format = FB_BGR888;

            fb_gfx_drawFastHLine(&fbData, ROI_X, ROI_Y, ROI_W, 0xFF0000);
            fb_gfx_drawFastHLine(&fbData, ROI_X, ROI_Y + ROI_H, ROI_W, 0xFF0000);
            fb_gfx_drawFastVLine(&fbData, ROI_X, ROI_Y, ROI_H, 0xFF0000);
            fb_gfx_drawFastVLine(&fbData, ROI_X + ROI_W, ROI_Y, ROI_H, 0xFF0000);

            free(bmpBuf); // avoid memory leak
        }
    }

    // Upload image
    if (UPLOAD_ENABLED) {
        if (WiFi.status() == WL_CONNECTED) {
            HTTPClient http;
            http.begin(serverUrl);
            http.addHeader("Content-Type", "image/jpeg");
            int responseCode = http.POST(fb->buf, fb->len);
            Serial.printf("Upload response: %d\n", responseCode);
            http.end();
        } else {
            Serial.println("⚠️ Wi-Fi not connected, upload skipped.");
        }
    } else {
        Serial.println("ℹ️ Upload disabled by config.");
    }

    esp_camera_fb_return(fb);
    //s->set_pixformat(s, PIXFORMAT_GRAYSCALE); // revert
    s->set_special_effect(s, SPECIAL_EFFECT_GRAYSCALE);
}

void drawGreenBoxDirect(camera_fb_t *fb) {
  if (fb->format == PIXFORMAT_RGB565) {
    uint16_t green = 0x07E0;
    uint16_t *pixels = (uint16_t *)fb->buf;

    for (int x = ROI_X; x < ROI_X + ROI_W; x++) {
      pixels[ROI_Y * fb->width + x] = green;
      pixels[(ROI_Y + ROI_H - 1) * fb->width + x] = green;
    }
    for (int y = ROI_Y; y < ROI_Y + ROI_H; y++) {
      pixels[y * fb->width + ROI_X] = green;
      pixels[y * fb->width + ROI_X + ROI_W - 1] = green;
    }
  }
}


/*void saveCapturedImage(camera_fb_t *fbData) {
  if (!fbData) return;

  // Free previous image if slot occupied
  if (recentImages[imageIndex].data) {
    free(recentImages[imageIndex].data);
  }

  uint8_t* bmpBuf = nullptr;
  size_t bmpLen = 0;
  // Serial.printf("Frame %dx%d len=%u | Free heap: %u | Free PSRAM: %u\n",
  //             fbData->width, fbData->height, fbData->len,
  //             ESP.getFreeHeap(), ESP.getFreePsram());
  if (fbData->len > 500000) {
    Serial.printf("Frame too large (%u bytes), skipping BMP conversion\n", fbData->len);
  } else if (psRamEnabled) {
    drawGreenBoxDirect(fbData);
  } else {
    // if (frame2bmp(fbData, &bmpBuf, &bmpLen) == ESP_OK) {
    //   fb_data_t fbData;
    //   fbData.width = fb->width;
    //   fbData.height = fb->height;
    //   fbData.data = bmpBuf;
    //   fbData.bytes_per_pixel = 3;
    //   fbData.format = FB_BGR888;

    //   drawGreenBox(&fbData);  // ✅ draw green ROI

    //   free(bmpBuf);
    // }
  }

  // Allocate new buffer
  recentImages[imageIndex].data = (uint8_t *)malloc(fbData->len);
  if (recentImages[imageIndex].data) {
    memcpy(recentImages[imageIndex].data, fbData->buf, fbData->len);
    recentImages[imageIndex].length = fbData->len;
    imageIndex = (imageIndex + 1) % MAX_IMAGES;
    if (totalImages < MAX_IMAGES) totalImages++;
    //Serial.printf("💾 Saved image #%d (len=%u bytes)\n", totalImages, fbData->len);
  } else {
    Serial.println("⚠️ Failed to allocate memory for saved image");
  }
}*/

void saveImageToSD(camera_fb_t* fb) {
  String filename = "/images/capture_" + String(millis()) + ".jpg";
  File file = SD_MMC.open(filename, FILE_WRITE);
  if (!file) {
    Serial.println("Failed to open file for writing");
    return;
  }
  file.write(fb->buf, fb->len);
  file.close();
  Serial.printf("📸 Saved %s (%u bytes)\n", filename.c_str(), fb->len);
}

camera_fb_t* cloneFrameBuffer(camera_fb_t* fb) {
  camera_fb_t* clone = (camera_fb_t*)malloc(sizeof(camera_fb_t));
  memcpy(clone, fb, sizeof(camera_fb_t));
  clone->buf = (uint8_t*)malloc(fb->len);
  memcpy(clone->buf, fb->buf, fb->len);
  return clone;
}

void freeClonedFrameBuffer(camera_fb_t* fbClone) {
  if (!fbClone) return;
  if (fbClone->buf) {
    free(fbClone->buf);
    fbClone->buf = NULL;
  }
  free(fbClone);
}

void save_image(camera_fb_t *fbData) {
    if (!fbData) return;

    drawGreenBoxDirect(fbData);

    // Create filename
    char filename[20];
    sprintf(filename, "/img_%d.jpg", image_index);

    // Save file
    File file = LittleFS.open(filename, FILE_WRITE);
    if (!file) {
        Serial.printf("Failed to open file %s for writing\n", filename);
    } else {
        file.write(fbData->buf, fbData->len);
        Serial.printf("Saved image to %s\n", filename);
        file.close();
    }

    // Update index for next image (circularly)
    image_index = (image_index + 1) % MAX_IMAGES;
}

// ======== MAIN LOOP ========
void loop() {

    camera_fb_t *fbCurr = esp_camera_fb_get();

    if (!fbCurr) {
        Serial.println("Camera capture failed; Failed to fetch framebuffer");
        delay(800);
        return;
    }

    camera_fb_t* fbCopy = cloneFrameBuffer(fbCurr);
    if (fbCurr) esp_camera_fb_return(fbCurr);

    if (motionDetector.detectMotion_new(fbCopy)) {
        motionDetected = true;
        Serial.println("Motion detected!");
        //saveCapturedImage(fbCopy);
        save_image(fbCopy);
    } else {
        motionDetected = false;
    }

    // Periodic capture logic, from your POC
    if (millis() - lastPeriodicCaptureTime > PERIODIC_CAPTURE_INTERVAL) {
        Serial.println("Periodic capture triggered.");
        save_image(fbCopy);
        //TODO; saveImageToSD(fbCopy);
        //TODO; captureAndSendImageJPEG(false); // no box for interval
        lastPeriodicCaptureTime = millis();
    }

    esp_camera_fb_return(fbCopy);
    delay(300);
}