// ESP32-CAM POST single image with robust response handling to https://pesticidefastapi.onrender.com/predict
// Replace WIFI_SSID and WIFI_PASSWORD then upload to an AI-Thinker ESP32-CAM board

#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>

const char* WIFI_SSID = "YOUR_WIFI";
const char* WIFI_PASSWORD = "YOUR_PASSWORD";
const char* HOST = "pesticidefastapi.onrender.com";
const char* PATH = "/predict";
const uint16_t PORT = 443;
const unsigned long CAPTURE_INTERVAL_MS = 30000; // 30 seconds between captures

// Camera pins for AI-Thinker
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

void startCamera() {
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
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_VGA;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x\n", err);
    while (true) delay(1000);
  }
}

bool connectWiFi(unsigned long timeoutMs = 20000) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > timeoutMs) {
      Serial.println("WiFi connect timeout");
      return false;
    }
    Serial.print(".");
    delay(500);
  }
  Serial.println();
  Serial.print("Connected, IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

String readHeadersAndGetContentLength(WiFiClientSecure &client) {
  String headers = "";
  String line;
  unsigned long start = millis();
  while (client.connected() && millis() - start < 5000) {
    line = client.readStringUntil('\n');
    if (line.length() == 0 || line == "\r") break;
    headers += line + "\n";
  }
  // find Content-Length header
  int idx = headers.indexOf("Content-Length:");
  if (idx >= 0) {
    int eol = headers.indexOf('\n', idx);
    String cl = headers.substring(idx + 15, eol);
    cl.trim();
    return cl;
  }
  return String(); // empty if not present
}

String readResponseBodyWithLength(WiFiClientSecure &client, int contentLen, unsigned long timeoutMs = 5000) {
  String body;
  if (contentLen <= 0) {
    unsigned long start = millis();
    while (millis() - start < timeoutMs) {
      while (client.available()) {
        char c = client.read();
        body += c;
      }
      if (body.length()) break;
      delay(10);
    }
    return body;
  }
  // read exact number of bytes
  int remaining = contentLen;
  unsigned long start = millis();
  while (remaining > 0 && millis() - start < timeoutMs) {
    if (client.available()) {
      uint8_t buf[256];
      int toRead = remaining > sizeof(buf) ? sizeof(buf) : remaining;
      int r = client.read(buf, toRead);
      if (r > 0) {
        body.concat((char*)buf, r);
        remaining -= r;
        start = millis(); // reset timeout when progress
      }
    } else {
      delay(5);
    }
  }
  return body;
}

bool postImageToServer(camera_fb_t* fb) {
  WiFiClientSecure client;
  client.setInsecure();
  if (!client.connect(HOST, PORT)) {
    Serial.println("Connection to host failed");
    return false;
  }

  String boundary = "----ESP32CAMBoundary";
  String startPayload = String("--") + boundary + "\r\n";
  startPayload += "Content-Disposition: form-data; name=\"file\"; filename=\"capture.jpg\"\r\n";
  startPayload += "Content-Type: image/jpeg\r\n\r\n";
  String endPayload = "\r\n" + String("--") + boundary + "--\r\n";

  String req = String("POST ") + PATH + " HTTP/1.1\r\n";
  req += String("Host: ") + HOST + "\r\n";
  req += "User-Agent: ESP32-CAM\r\n";
  req += "Accept: */*\r\n";
  req += "Content-Type: multipart/form-data; boundary=" + boundary + "\r\n";
  uint32_t contentLength = startPayload.length() + fb->len + endPayload.length();
  req += "Content-Length: " + String(contentLength) + "\r\n";
  req += "Connection: close\r\n\r\n";

  // send headers and multipart preamble
  if (client.print(req) == 0) {
    Serial.println("Failed to send request headers");
    client.stop();
    return false;
  }
  if (client.print(startPayload) == 0) {
    Serial.println("Failed to send multipart header");
    client.stop();
    return false;
  }

  // send image in chunks
  size_t remaining = fb->len;
  const uint8_t* buf = fb->buf;
  const size_t chunkSize = 1024;
  while (remaining) {
    size_t toWrite = remaining > chunkSize ? chunkSize : remaining;
    size_t written = client.write(buf, toWrite);
    if (written != toWrite) {
      Serial.println("Failed to write image chunk");
      client.stop();
      return false;
    }
    buf += toWrite;
    remaining -= toWrite;
  }

  // send end payload
  if (client.print(endPayload) == 0) {
    Serial.println("Failed to send multipart end");
    client.stop();
    return false;
  }

  // read status line
  String statusLine = client.readStringUntil('\n');
  statusLine.trim();
  Serial.print("Status: ");
  Serial.println(statusLine);

  // read headers and extract content length if present
  String clStr = readHeadersAndGetContentLength(client);
  int contentLen = 0;
  if (clStr.length()) contentLen = clStr.toInt();

  // read body using content length if available otherwise with timeout
  String body = readResponseBodyWithLength(client, contentLen, 5000);

  if (body.length()) {
    Serial.print("Response body: ");
    Serial.println(body);
  } else {
    Serial.println("No response body received or timed out");
  }

  client.stop();
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  startCamera();
  Serial.println("Camera initialized");
  if (!connectWiFi()) {
    Serial.println("Failed to connect WiFi, rebooting in 10s");
    delay(10000);
    ESP.restart();
  }
}

void loop() {
  static unsigned long lastCapture = 0;
  if (millis() - lastCapture < CAPTURE_INTERVAL_MS) {
    delay(100);
    return;
  }
  lastCapture = millis();

  Serial.println("Capturing frame");
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Camera capture failed");
    return;
  }

  Serial.printf("Captured %u bytes\n", fb->len);
  bool ok = postImageToServer(fb);
  if (ok) Serial.println("Request completed");
  else Serial.println("Request failed");
  esp_camera_fb_return(fb);
}
