// ESP32 wireless multi-LED controller with buzzer feedback
// Supports commands like:
//  1 A    -> turn on pump1 and field A simultaneously for runDuration then turn off and beep buzzer 3 times
//  1AB    -> turn on pump1 and fields A and B
//  1 2 A  -> turn on pump1, pump2 and field A
// Optional runtime in ms can be appended after a space or a ':' e.g. "1AB 8000" or "1AB:8000"
// Web endpoint: http://<AP_IP>/cmd?c=1AB  or use the web form on root page
//
// Pin mapping
const int PUMP1 = 13; // "1"
const int PUMP2 = 12; // "2"
const int PUMP3 = 14; // "3"
const int PUMP4 = 27; // "4"

const int FIELD_A = 26; // "A"
const int FIELD_B = 25; // "B"
const int FIELD_C = 33; // "C"
const int FIELD_D = 32; // "D"

const int BUZZER = 2;   // buzzer on GPIO2

// Default AP credentials - change as needed
const char* ssid     = "ESP32-Network";
const char* password = "Esp32-Password";

#include <WiFi.h>

WiFiServer server(80);
String header = "";

// default run time in milliseconds if user does not specify
unsigned long defaultRunDuration = 5000;

// helper arrays for easier handling
const int allPins[] = { PUMP1, PUMP2, PUMP3, PUMP4, FIELD_A, FIELD_B, FIELD_C, FIELD_D };

// Forward declarations
void handleClient(WiFiClient &client);
void serveRoot(WiFiClient &client, String currentCmd);
String urlDecode(const String &str);
void executeCommand(const String &cmdRaw);
void setOutputsForCommand(const String &cmdTokens, bool on);
void beepBuzzer3times();
String extractPathFromHeader(const String &h);

void setup() {
  Serial.begin(115200);

  // configure pins
  pinMode(PUMP1, OUTPUT); digitalWrite(PUMP1, LOW);
  pinMode(PUMP2, OUTPUT); digitalWrite(PUMP2, LOW);
  pinMode(PUMP3, OUTPUT); digitalWrite(PUMP3, LOW);
  pinMode(PUMP4, OUTPUT); digitalWrite(PUMP4, LOW);

  pinMode(FIELD_A, OUTPUT); digitalWrite(FIELD_A, LOW);
  pinMode(FIELD_B, OUTPUT); digitalWrite(FIELD_B, LOW);
  pinMode(FIELD_C, OUTPUT); digitalWrite(FIELD_C, LOW);
  pinMode(FIELD_D, OUTPUT); digitalWrite(FIELD_D, LOW);

  pinMode(BUZZER, OUTPUT); digitalWrite(BUZZER, LOW);

  // start soft AP
  WiFi.softAP(ssid, password);
  Serial.println();
  Serial.print("AP IP address: ");
  Serial.println(WiFi.softAPIP());

  server.begin();
}

void loop() {
  WiFiClient client = server.available();
  if (client) {
    handleClient(client);
  }
}

// process incoming HTTP client
void handleClient(WiFiClient &client) {
  header = "";
  String currentLine = "";
  unsigned long startMillis = millis();
  unsigned long timeoutTime = 2000; // 2s to receive request
  bool requestLineCaptured = false;
  String requestPath = "/";

  while (client.connected() && (millis() - startMillis) <= timeoutTime) {
    if (client.available()) {
      char c = client.read();
      header += c;
      if (c == '\n') {
        if (!requestLineCaptured) {
          // capture the request line (first line of HTTP request)
          int idxGet = header.indexOf("GET ");
          if (idxGet >= 0) {
            int idxStart = idxGet + 4;
            int idxSpace = header.indexOf(' ', idxStart);
            if (idxSpace > idxStart) {
              requestPath = header.substring(idxStart, idxSpace);
              requestLineCaptured = true;
            }
          }
        }
        // detect end of headers (blank line)
        if (currentLine.length() == 0) {
          // send response
          if (requestPath.startsWith("/cmd")) {
            // support query parameter ?c=...
            String cmdValue = "";
            int qidx = requestPath.indexOf('?');
            if (qidx >= 0) {
              String query = requestPath.substring(qidx + 1);
              // find c= or cmd=
              int cpos = query.indexOf("c=");
              if (cpos < 0) cpos = query.indexOf("cmd=");
              if (cpos >= 0) {
                int valStart = cpos;
                if (query.substring(cpos, cpos+4) == "cmd=") valStart = cpos + 4;
                else valStart = cpos + 2;
                cmdValue = query.substring(valStart);
                // if there are more params remove them
                int amp = cmdValue.indexOf('&');
                if (amp >= 0) cmdValue = cmdValue.substring(0, amp);
                cmdValue = urlDecode(cmdValue);
              }
            }
            // also support /cmd/1AB style
            if (cmdValue.length() == 0) {
              // path like /cmd/1AB or /cmd/1AB:5000
              int slash = requestPath.indexOf('/', 1); // first slash after leading
              if (slash >= 0) {
                int nextSlash = requestPath.indexOf('/', slash + 1);
                String tail = requestPath.substring(slash + 1); // e.g. cmd/1AB
                if (tail.startsWith("cmd/")) {
                  String payload = tail.substring(4);
                  if (payload.length() > 0) {
                    cmdValue = urlDecode(payload);
                  }
                }
              }
            }

            // if cmd present execute it and return simple status page
            if (cmdValue.length() > 0) {
              // send basic headers
              client.println("HTTP/1.1 200 OK");
              client.println("Content-type:text/html");
              client.println("Connection: close");
              client.println();
              client.println("<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
              client.println("<title>ESP32 Command Result</title></head><body>");
              client.print("<h3>Received command: ");
              client.print(cmdValue);
              client.println("</h3><p>Executing...</p>");
              client.println("</body></html>");
              client.println();
              // execute after sending response
              executeCommand(cmdValue);
            } else {
              // no cmd parameter, just show the web UI
              serveRoot(client, "");
            }
          } else {
            // root or other, show UI
            serveRoot(client, "");
          }
          break;
        } else {
          currentLine = "";
        }
      } else if (c != '\r') {
        currentLine += c;
      }
    }
  }
  // clear header for next client
  header = "";
  delay(1);
  client.stop();
}

// simple web UI with a form to send commands
void serveRoot(WiFiClient &client, String currentCmd) {
  client.println("HTTP/1.1 200 OK");
  client.println("Content-type:text/html");
  client.println("Connection: close");
  client.println();
  client.println("<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
  client.println("<title>ESP32 Multi LED Control</title>");
  client.println("<style>html{font-family:monospace;text-align:center;} input{font-size:18px;padding:8px;} button{font-size:18px;padding:8px;margin-left:8px;}</style>");
  client.println("</head><body>");
  client.println("<h2>ESP32 Wireless LED Controller</h2>");
  client.println("<p>Enter command examples: 1 A  or 1AB  or 1 2 A  optionally append runtime in ms e.g. 1AB 8000</p>");
  client.println("<form action=\"/cmd\" method=\"get\">");
  client.println("Command: <input name=\"c\" placeholder=\"e.g. 1AB 5000\">");
  client.println("<button type=\"submit\">Send</button>");
  client.println("</form>");
  client.println("<hr>");
  client.println("<h4>Pin mapping</h4>");
  client.println("<p>1->GPIO13 pump1  2->GPIO12 pump2  3->GPIO14 pump3  4->GPIO27 pump4</p>");
  client.println("<p>A->GPIO26 FieldA  B->GPIO25 FieldB  C->GPIO33 FieldC  D->GPIO32 FieldD</p>");
  client.println("</body></html>");
  client.println();
}

// percent decode minimal
String urlDecode(const String &str) {
  String ret = "";
  char ch;
  for (unsigned int i = 0; i < str.length(); i++) {
    if (str[i] == '+') ret += ' ';
    else if (str[i] == '%' && i + 2 < str.length()) {
      String hex = str.substring(i + 1, i + 3);
      ch = (char) strtol(hex.c_str(), NULL, 16);
      ret += ch;
      i += 2;
    } else {
      ret += str[i];
    }
  }
  return ret;
}

// main executor: parse raw command string and perform actions
void executeCommand(const String &cmdRaw) {
  // normalize: remove leading/trailing spaces
  String s = cmdRaw;
  s.trim();
  if (s.length() == 0) return;

  // split off optional run duration if present as last token separated by space or colon
  unsigned long runDuration = defaultRunDuration;
  String cmdPart = s;

  // check for colon style "1AB:5000"
  int colon = s.lastIndexOf(':');
  if (colon > 0) {
    String maybeNum = s.substring(colon + 1);
    maybeNum.trim();
    bool allDigits = true;
    for (unsigned int i = 0; i < maybeNum.length(); i++) if (!isDigit(maybeNum[i])) allDigits = false;
    if (allDigits && maybeNum.length() > 0) {
      runDuration = (unsigned long) atoll(maybeNum.c_str());
      cmdPart = s.substring(0, colon);
      cmdPart.trim();
    }
  } else {
    // check last whitespace separated token
    int lastSpace = s.lastIndexOf(' ');
    if (lastSpace > 0) {
      String lastTok = s.substring(lastSpace + 1);
      lastTok.trim();
      bool allDigits = true;
      for (unsigned int i = 0; i < lastTok.length(); i++) if (!isDigit(lastTok[i])) allDigits = false;
      if (allDigits && lastTok.length() > 0) {
        runDuration = (unsigned long) atoll(lastTok.c_str());
        cmdPart = s.substring(0, lastSpace);
        cmdPart.trim();
      }
    }
  }

  // now cmdPart may contain spaces, commas etc. Clean it: remove commas, multiple spaces
  String clean = "";
  for (unsigned int i = 0; i < cmdPart.length(); i++) {
    char c = cmdPart[i];
    if (c == ',' ) c = ' ';
    clean += c;
  }
  clean.trim();

  // build a single token string of meaningful characters: digits 1-4 and letters A-D
  String tokenChars = "";
  for (unsigned int i = 0; i < clean.length(); i++) {
    char c = clean[i];
    if (c == ' ') continue;
    if (isDigit(c)) {
      // allow only 1-4
      if (c >= '1' && c <= '4') tokenChars += c;
    } else {
      // letters, uppercase them
      char up = c;
      if (up >= 'a' && up <= 'z') up = up - 'a' + 'A';
      if (up >= 'A' && up <= 'D') tokenChars += up;
    }
  }

  if (tokenChars.length() == 0) {
    Serial.println("No valid tokens found in command");
    return;
  }

  Serial.print("Executing tokens: ");
  Serial.print(tokenChars);
  Serial.print(" for ");
  Serial.print(runDuration);
  Serial.println(" ms");

  // set pins ON for all tokens
  setOutputsForCommand(tokenChars, true);

  // wait for runtime
  delay(runDuration);

  // turn off all outputs that were turned on
  setOutputsForCommand(tokenChars, false);

  // beep buzzer 3 times
  beepBuzzer3times();
}

// set or clear outputs corresponding to token string
void setOutputsForCommand(const String &cmdTokens, bool on) {
  for (unsigned int i = 0; i < cmdTokens.length(); i++) {
    char c = cmdTokens[i];
    int pin = -1;
    if (c >= '1' && c <= '4') {
      if (c == '1') pin = PUMP1;
      if (c == '2') pin = PUMP2;
      if (c == '3') pin = PUMP3;
      if (c == '4') pin = PUMP4;
    } else {
      // letters
      if (c == 'A') pin = FIELD_A;
      else if (c == 'B') pin = FIELD_B;
      else if (c == 'C') pin = FIELD_C;
      else if (c == 'D') pin = FIELD_D;
    }
    if (pin >= 0) {
      digitalWrite(pin, on ? HIGH : LOW);
      Serial.print("Pin ");
      Serial.print(pin);
      Serial.print(on ? " HIGH" : " LOW");
      Serial.println();
    }
  }
}

// simple buzzer: three beeps, 150ms on, 150ms off
void beepBuzzer3times() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(BUZZER, HIGH);
    delay(150);
    digitalWrite(BUZZER, LOW);
    delay(150);
  }
}
