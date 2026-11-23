#include "FS.h"
#include "SD_MMC.h"     // or "SD.h" if using SPI mode

String listSDImages() {
  String html = "<html><body><h2>ESP32S3 - Last Captures</h2>";
  File root = SD_MMC.open("/images/");
  File file = root.openNextFile();
  while (file) {
    String name = file.name();
    if (name.endsWith(".jpg")) {
      html += "<div><img src='" + name + "' width='320'><br>" + name + "</div>";
    }
    file = root.openNextFile();
  }
  html += "</body></html>";
  return html;
}

File getSDImage(const String &uri) {
  // Remove leading slash if needed
  String cleanPath = uri;
  if (cleanPath.startsWith("/")) cleanPath.remove(0, 1);

  // If it starts with "images/", remove that too
  if (cleanPath.startsWith("images/")) cleanPath.remove(0, 7);

  // Build the full SD path
  String fullPath = "/images/" + cleanPath;

  // Open the file on SD
  File file = SD_MMC.open(fullPath);
  if (!file || file.isDirectory()) {
    Serial.printf("⚠️ getSDImage: failed to open '%s'\n", fullPath.c_str());
  } else {
    Serial.printf("📂 getSDImage: opened '%s' (%u bytes)\n",
                  fullPath.c_str(), file.size());
  }
  return file;  // ✅ leave it open for the caller to stream/close
}
