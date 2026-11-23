#define CAMERA_MODEL_ESP32S3_EYE // Has PSRAM

#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include "FS.h"
#include "SD_MMC.h"     // or "SD.h" if using SPI mode

#include "img_converters.h"
#include "fb_gfx.h"

#include "sdkconfig.h"
#include "camera_pins.h"
#include "sd_helpers.h"

// ======== CONFIG ========
// const char* ssid = "SpectrumSetup-FED0";
// const char* password = "minutereport439";
const char *ssid = "CenturyLink7558";
const char *password = "cutydvhx3fh2wu";
// const char *ssid = "Paradox";
// const char *password = "G0dz1ll4!M0nst3r";
const char* serverUrl = "http://YOUR_RASPBERRYPI_IP:8000/upload";  // FastAPI endpoint

// Capture every N seconds (even without motion)
const unsigned long CAPTURE_INTERVAL = 30000; // 30 seconds   300000; // 5 minutes

// Motion detection settings
#define ROI_X 60     // Region of interest top-left X
#define ROI_Y 40     // Region of interest top-left Y
#define ROI_W 160    // ROI width
#define ROI_H 120    // ROI height
#define MOTION_THRESHOLD 81  // % pixel difference triggering motion

// Show bounding box overlay (set to false to disable)
#define SHOW_BOUNDING_BOX true

#define UPLOAD_ENABLED false


#define SPECIAL_EFFECT_NONE 0       // None
#define SPECIAL_EFFECT_NEGATIVE 1   // Negative
#define SPECIAL_EFFECT_GRAYSCALE 2  // Grayscale
#define SPECIAL_EFFECT_RED 3        // None
#define SPECIAL_EFFECT_GREEN 4      // None
#define SPECIAL_EFFECT_BLUE 5       // None
#define SPECIAL_EFFECT_SEPIA 6      // None


#define MAX_IMAGES 10
WebServer server(80);

struct StoredImage {
  uint8_t *data;
  size_t length;
};

StoredImage recentImages[MAX_IMAGES];
int imageIndex = 0;
int totalImages = 0;

unsigned long lastCaptureTime = 0;
bool motionDetected = false;
bool psRamEnabled = false;
char* localIPAddress = "";


// ======== SETUP ========

bool initSDCard() {
  //SD_MMC.setPins(SD_MMC_CLK, SD_MMC_CMD, SD_MMC_D0)
  if (!SD_MMC.begin()) {  // 'true' = 1-bit mode
    Serial.println("SD Card Mount Failed");
    return false;
  }
  uint8_t cardType = SD_MMC.cardType();
  if (cardType == CARD_NONE) {
    Serial.println("No SD card attached");
    return false;
  }
  Serial.println("✅ SD Card initialized.");
  return true;
}

void setup() {
  Serial.begin(115200);
  initSDCard();
  WiFi.begin(ssid, password);
  WiFi.setSleep(false);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  //localIPAddress = WiFi.localIP().toString().c_str();
  //Serial.printf("\nConnected! IP Address: %s\n", localIPAddress);
  Serial.print("\nConnected! IP Address: ");
  Serial.println(WiFi.localIP());

  // Camera setup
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
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  //config.frame_size = FRAMESIZE_QVGA;         // 320x240
  //config.pixel_format = PIXFORMAT_GRAYSCALE;  // DOES NOT WORK; grayscale for motion detection
  config.frame_size = FRAMESIZE_QVGA;
  config.pixel_format = PIXFORMAT_JPEG;         // for streaming
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  //config.fb_location = CAMERA_FB_IN_DRAM;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  // if PSRAM IC present, init with UXGA resolution and higher JPEG quality
  //                      for larger pre-allocated frame buffer.
  if (config.pixel_format == PIXFORMAT_JPEG) {
    if (psramFound()) {
      psRamEnabled = true;
      config.jpeg_quality = 10;
      config.fb_count = 2; // if using PSRAM it needs to be set to 2
      config.grab_mode = CAMERA_GRAB_LATEST;
      Serial.println("Camera config updated, psramFound");
    } else {
      // Limit the frame size when PSRAM is not available
      config.frame_size = FRAMESIZE_QVGA;
      config.fb_location = CAMERA_FB_IN_DRAM;
      Serial.println("Camera config updated, no psramFound, using DRAM");
    }
  } else {
//if CONFIG_IDF_TARGET_ESP32S3
//    config.fb_count = 2; // BM; setting this lower on an S3 seems to be an issue, need to understand this setting more
//#endif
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
  // initial sensors are flipped vertically and colors are a bit saturated
  // if (s->id.PID == OV3660_PID) {
  //   s->set_vflip(s, 1);        // flip it back
  //   s->set_brightness(s, 1);   // up the brightness just a bit
  //   s->set_saturation(s, -2);  // lower the saturation
  // }
  // // drop down frame size for higher initial frame rate
  // if (config.pixel_format == PIXFORMAT_JPEG) {
  //   s->set_framesize(s, FRAMESIZE_QVGA);
  // }

// #if defined(CAMERA_MODEL_M5STACK_WIDE) || defined(CAMERA_MODEL_M5STACK_ESP32CAM)
//   s->set_vflip(s, 1);
//   s->set_hmirror(s, 1);
// #endif

#if defined(CAMERA_MODEL_ESP32S3_EYE)
  s->set_vflip(s, 1);
#endif

  Serial.println("Camera ready!");
  Serial.printf("Free heap: %u\n", esp_get_free_heap_size());
  lastCaptureTime = millis();

  server.on("/", []() {
    String html = "<html><head><title>ESP32-CAM Motion Gallery</title></head><body style='background:#111;color:#eee;font-family:sans-serif'>";
    html += "<h2>📸 AviEyRe Motion Gallery (last 10)</h2>";
    html += "<div style='display:flex;flex-wrap:wrap;gap:8px'>";
    
    for (int i = 0; i < totalImages; i++) {
      int idx = (imageIndex - 1 - i + MAX_IMAGES) % MAX_IMAGES;
      html += "<div><img src='/buffeldonk/" + String(idx) + "' width='320' style='border:2px solid #0f0;border-radius:6px;'/></div>";
    }
    html += "</div></body></html>";
    server.send(200, "text/html", html);
  });

  server.on("/buffeldonk/", []() {
    Serial.println("Looking for /buffeldonk/ Image");
    String uri = server.uri();
    int idx = uri.substring(uri.lastIndexOf("/") + 1).toInt();
    if (idx >= 0 && idx < MAX_IMAGES && recentImages[idx].data) {
      Serial.printf("Found image %d, content length %d\n", idx, recentImages[idx].length);
      server.sendHeader("Content-Type", "image/jpeg");
      server.send_P(200, "image/jpeg", (char*)recentImages[idx].data, recentImages[idx].length);
    } else {
      Serial.printf("Image %d, not found or no content %d\n", idx, recentImages[idx].length);
      server.send(404, "text/plain", "Image not found");
    }
  });

  server.on("/captures", []() {
    server.send(200, "text/html", listSDImages());
  });
  server.onNotFound([]() {
    String uri = server.uri();  // e.g. "/images/photo_123.jpg"
    Serial.printf("Looking for %s\n", uri.c_str());
    if (uri.startsWith("/buffeldonk/")) {
      int idx = uri.substring(uri.lastIndexOf("/") + 1).toInt();
      if (idx >= 0 && idx < MAX_IMAGES && recentImages[idx].data) {
        Serial.printf("Found image %d, content length %d\n", idx, recentImages[idx].length);
        server.sendHeader("Content-Type", "image/jpeg");
        server.send_P(200, "image/jpeg", (char*)recentImages[idx].data, recentImages[idx].length);
      } else {
        Serial.printf("Image %d, not found or no content %d\n", idx, recentImages[idx].length);
        server.send(404, "text/plain", "Image not found");
      }
    } else {
      File image = getSDImage(uri);
      if (!image) {
        server.send(404, "text/plain", "File not found");
      } else {;
        server.streamFile(image, "image/jpeg");
      }
    }
  });

  server.begin();
  Serial.println("🌐 Web server started on port 80");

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

// ======== MOTION DETECTION ========
bool detectMotion(camera_fb_t* fbPrev, camera_fb_t* fbCurr) {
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


void drawGreenBox(fb_data_t *fbData) {
  uint32_t green = 0x00FF00;
  fb_gfx_drawFastHLine(fbData, ROI_X, ROI_Y, ROI_W, green);
  fb_gfx_drawFastHLine(fbData, ROI_X, ROI_Y + ROI_H, ROI_W, green);
  fb_gfx_drawFastVLine(fbData, ROI_X, ROI_Y, ROI_H, green);
  fb_gfx_drawFastVLine(fbData, ROI_X + ROI_W, ROI_Y, ROI_H, green);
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


void saveCapturedImage(camera_fb_t *fbData) {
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
}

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

// ======== MAIN LOOP ========
void loop() {

  server.handleClient();

  static camera_fb_t *fbPrev = NULL;
  camera_fb_t *fbCurr = esp_camera_fb_get();

  if (!fbCurr) {
    Serial.println("Capture failed; Failed to fetch framebuffer");
    delay(800);
    return;
  }

  camera_fb_t* fbCopy = cloneFrameBuffer(fbCurr);
  if (fbCurr) esp_camera_fb_return(fbCurr);

  bool motion = detectMotion(fbPrev, fbCopy);
  unsigned long now = millis();

  if (fbPrev) {
    freeClonedFrameBuffer(fbPrev);
  }
  fbPrev = fbCopy;
  if (motion && !motionDetected) {
    motionDetected = true;
    Serial.println("Motion detected!");
    // Save it for web gallery
    saveCapturedImage(fbPrev);
    //captureAndSendImageJPEG(true);  // with bounding box if enabled
  } else if (!motion) {
    motionDetected = false;
  }

  if (now - lastCaptureTime > CAPTURE_INTERVAL) {
    Serial.println("Periodic capture");
    saveImageToSD(fbPrev);
    //captureAndSendImageJPEG(false); // no box for interval
    lastCaptureTime = now;
  }

  delay(300);
}
