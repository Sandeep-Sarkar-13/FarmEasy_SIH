#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

const char* ssid = "Sarthak's Area";
const char* password = "Feather@@";
const char* apiURL = "https://pesticidefastapi.onrender.com/health";

WiFiClientSecure secureClient;
HTTPClient http;
unsigned long lastRequest = 0;
const unsigned long requestInterval = 10000; // 10 seconds

void connectWiFi() {
  Serial.print("Connecting to WiFi ");
  Serial.print(ssid);
  WiFi.begin(ssid, password);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > 20000) { // 20 second timeout
      Serial.println(" Failed to connect within timeout");
      return;
    }
    Serial.print(".");
    delay(500);
  }
  Serial.println();
  Serial.print("WiFi connected, IP: ");
  Serial.println(WiFi.localIP());
}

void makeRequest() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected. Attempting reconnect.");
    connectWiFi();
    if (WiFi.status() != WL_CONNECTED) return;
  }

  secureClient.setInsecure(); // skip certificate validation for quick testing
  http.begin(secureClient, apiURL);
  int httpCode = http.GET();

  if (httpCode > 0) {
    Serial.print("HTTP code: ");
    Serial.println(httpCode);
    String payload = http.getString();
    Serial.print("Response: ");
    Serial.println(payload);
  } else {
    Serial.print("Request failed, error: ");
    Serial.println(http.errorToString(httpCode).c_str());
  }

  http.end();
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  connectWiFi();
  // Do an immediate request once at startup
  makeRequest();
  lastRequest = millis();
}

void loop() {
  if (millis() - lastRequest >= requestInterval) {
    makeRequest();
    lastRequest = millis();
  }
}

