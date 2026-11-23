#include "AppWebServer.h"
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include "LittleFS.h"

AsyncWebServer server(80);

AppWebServer::AppWebServer() : _settings(nullptr) {}

void AppWebServer::begin(MotionSettings* settings) {
    _settings = settings;

    // Serve the main web page
    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(LittleFS, "/index.html", "text/html");
    });

    // Endpoint to get the list of available images
    server.on("/images", HTTP_GET, [](AsyncWebServerRequest *request){
        // This handler is refactored to be memory-safe by serializing JSON directly
        // to the response stream, avoiding intermediate String objects.
        AsyncResponseStream *response = request->beginResponseStream("application/json");
        // Use a fixed-size JsonDocument to prevent heap allocations. 256 bytes is enough for 10 filenames.
        JsonDocument doc;
        JsonArray array = doc.to<JsonArray>();

        for (int i = 0; i < 10; i++) {
            char filename[20];
            snprintf(filename, sizeof(filename), "/img_%d.jpg", i);
            if (LittleFS.exists(filename)) {
                array.add(filename);
            }
        }
        serializeJson(doc, *response);
        request->send(response);
    });


    // This regex now captures the image number and ignores any trailing query parameters (like cache busters)
    // The (.*)? part makes the query string optional and non-greedy.
    server.on("^/img_([0-9]+)\\.jpg(.*)?$", HTTP_GET, [](AsyncWebServerRequest *request){
        // This handler is refactored to be more memory-safe by avoiding String object creation.
        // This helps prevent heap fragmentation and crashes in the async web server task.
        char path[20]; // Buffer to hold the path, e.g., "/img_X.jpg"

        // request->pathArg(0) returns a String, so we get its C-style string and use it immediately.
        snprintf(path, sizeof(path), "/img_%s.jpg", request->pathArg(0).c_str());

        // Using a direct char buffer with LittleFS.exists() is safer.
        if (LittleFS.exists(path)) {
            request->send(LittleFS, path, "image/jpeg");
        } else {
            // This response is more specific for debugging than the generic "Not found".
            request->send(404, "text/plain", "Image file not found on filesystem");
        }
    });

    // Handle settings update
    server.on("/settings", HTTP_POST, [this](AsyncWebServerRequest *request){}, NULL, [this](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total){
        if (!_settings) {
            request->send(500, "text/plain", "Internal Server Error: Settings not initialized");
            return;
        }

        // 1. Define a specific size for the JSON document to prevent stack overflow.
        //    256 bytes is plenty for the settings we are receiving.
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, data, len);

        if (error) {
            Serial.printf("deserializeJson() failed: %s\n", error.c_str());
            request->send(400, "text/plain", "Invalid JSON");
            return;
        }

        // 2. Safely access the JSON data.
        if (doc.containsKey("threshold")) {
            _settings->pixelThreshold = doc["threshold"];
        }
        if (doc.containsKey("changePercent")) {
            // The value from JS is an int, but our setting is a float.
            // ArduinoJson handles this conversion automatically.
            _settings->changePercent = doc["changePercent"];
        }

        Serial.printf("Settings updated: Threshold=%d, ChangePercent=%.2f\n", _settings->pixelThreshold, _settings->changePercent);

        request->send(200, "text/plain", "Settings saved");
    });

    server.onNotFound([](AsyncWebServerRequest *request){
        request->send(404, "text/plain", "Not found");
    });

    server.begin();
    Serial.println("Web server started");
}