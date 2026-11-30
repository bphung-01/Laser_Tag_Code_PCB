// lasertag_link.ino
// Firmware for both WiFi ESP clicks (ESP8266) in the two-board cowboy duel.
// Set ROLE_HOST below, then flash with ESP_Programmer/flash_esp.bat.
//
//   ROLE_HOST 1 (Board 1's click):
//     - Creates the "LaserTagDuel" Wi-Fi network (open, 192.168.4.1).
//     - Web server: every browser request is sent to the MCU as one line,
//       "/REQ:<path>\n", and the MCU's reply is passed back to the browser
//       until "</html>" or 200 ms of silence. This is the same protocol as
//       the E155 course firmware, so the MCU's web.c works with both.
//   ROLE_HOST 0 (Board 2's click):
//     - Joins "LaserTagDuel" (and rejoins if it drops).
//
//   Both: board-to-board messages.
//     - A line from the MCU that starts with "#LT:" goes to the other ESP
//       over UDP (port 4210), which writes it to its MCU as a line. These
//       lines are never mixed into a web reply.
//     - Board 2's ESP sends a heartbeat to Board 1's every second; Board 1
//       answers. Each ESP tells its MCU "#LT:LINK,1" when it hears the other
//       ESP and "#LT:LINK,0" after 3.5 s of silence, and repeats the
//       current state every 2 s (so a Nucleo reset picks it up).
//
// Serial to the MCU: 125000 baud (USART1 on PA9/PA10).

#include <ESP8266WiFi.h>
#include <WiFiUdp.h>

// 1 = Board 1's click (hosts the network and the web page)
// 0 = Board 2's click (joins it)
#define ROLE_HOST 1

static const char     WIFI_NAME[]       = "LaserTagDuel";
static const uint16_t LINK_PORT         = 4210;
static const uint32_t MCU_BAUD          = 125000;
static const uint32_t HEARTBEAT_MS      = 1000;
static const uint32_t LINK_TIMEOUT_MS   = 3500;
static const uint32_t MCU_REPLY_GAP_MS  = 200;   // web reply ends after this much silence
static const uint32_t HTTP_HEADER_MS    = 500;   // time to read a browser's request

static const char LINK_PREFIX[] = "#LT:";        // MCU <-> MCU messages
static const char HEARTBEAT[]   = "#ESP:HB";     // ESP <-> ESP only
static const char HEARTBEAT_OK[] = "#ESP:HBOK";

WiFiUDP   udp;
IPAddress otherIP;
bool      otherKnown = false;    // host: learned from the first heartbeat
bool      heardOther = false;
uint32_t  lastHeard  = 0;
bool      linkUp     = false;

#if ROLE_HOST
WiFiServer server(80);
#endif

///////////////////////////////////////////////////////////////////////////////
// Link messages
///////////////////////////////////////////////////////////////////////////////

static bool isLinkMsg(const char *s) {
  return strncmp(s, LINK_PREFIX, 4) == 0;
}

static void sendToOther(const char *msg, size_t len) {
  if (!otherKnown) return;
  udp.beginPacket(otherIP, LINK_PORT);
  udp.write((const uint8_t *)msg, len);
  udp.endPacket();
}

// Tells the MCU the link state when it changes, and again every
// LINK_REPEAT_MS so an MCU that was reset later still finds out.
static const uint32_t LINK_REPEAT_MS = 2000;

static void setLink(bool up) {
  static uint32_t lastSent = 0;
  if (up == linkUp && millis() - lastSent < LINK_REPEAT_MS) return;
  linkUp   = up;
  lastSent = millis();
  Serial.print(LINK_PREFIX);
  Serial.print(up ? "LINK,1\n" : "LINK,0\n");
}

// Messages from the other ESP
static void pumpUdp() {
  while (udp.parsePacket() > 0) {
    char buf[128];
    int len = udp.read(buf, sizeof(buf) - 1);
    if (len <= 0) continue;
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) len--;
    buf[len] = '\0';

#if ROLE_HOST
    if (strcmp(buf, HEARTBEAT) == 0) {          // Board 2 checking in
      otherIP    = udp.remoteIP();
      otherKnown = true;
      heardOther = true;
      lastHeard  = millis();
      sendToOther(HEARTBEAT_OK, strlen(HEARTBEAT_OK));
      continue;
    }
#else
    if (strcmp(buf, HEARTBEAT_OK) == 0) {       // Board 1 answered
      heardOther = true;
      lastHeard  = millis();
      continue;
    }
#endif
    if (isLinkMsg(buf)) {                       // for our MCU
      heardOther = true;
      lastHeard  = millis();
      Serial.write((const uint8_t *)buf, len);
      Serial.write('\n');
    }
  }
}

// MCU bytes outside a web reply: only "#LT:" lines matter.
static char   idleLine[128];
static size_t idleLen = 0;

static void pumpMcu() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      idleLine[idleLen] = '\0';
      if (idleLen >= 4 && isLinkMsg(idleLine)) sendToOther(idleLine, idleLen);
      idleLen = 0;
    } else if (idleLen < sizeof(idleLine) - 1) {
      idleLine[idleLen++] = c;
    } else {
      idleLen = 0;                              // too long: not a message
    }
  }
}

#if ROLE_HOST
///////////////////////////////////////////////////////////////////////////////
// Web server (host only)
///////////////////////////////////////////////////////////////////////////////

// Sorting the MCU's reply: a line that starts with "#LT:" is a message for
// the other board, anything else is web page text.
enum LineMode { AT_LINE_START, PAGE_TEXT, LINK_LINE };
static LineMode lineMode;
static char     replyLine[128];
static size_t   replyLen;

static void replyChar(char c, String &page) {
  if (lineMode == AT_LINE_START) {
    replyLine[replyLen++] = c;
    if (c == LINK_PREFIX[replyLen - 1]) {       // still looks like "#LT:"
      if (replyLen == 4) lineMode = LINK_LINE;
      return;
    }
    for (size_t i = 0; i < replyLen; i++) page += replyLine[i];
    replyLen = 0;
    lineMode = (c == '\n') ? AT_LINE_START : PAGE_TEXT;
    return;
  }

  if (lineMode == PAGE_TEXT) {
    page += c;
    if (c == '\n') lineMode = AT_LINE_START;
    return;
  }

  // LINK_LINE
  if (c == '\n') {
    while (replyLen > 0 && replyLine[replyLen - 1] == '\r') replyLen--;
    sendToOther(replyLine, replyLen);
    replyLen = 0;
    lineMode = AT_LINE_START;
  } else if (replyLen < sizeof(replyLine) - 1) {
    replyLine[replyLen++] = c;
  }
}

// Sends "/REQ:<path>" to the MCU and returns its reply.
static String askMcu(const String &path) {
  pumpMcu();                                    // pass on any waiting message first
  lineMode = AT_LINE_START;
  replyLen = 0;

  Serial.print("/REQ:");
  Serial.print(path);
  Serial.print('\n');

  String page;
  page.reserve(2048);
  uint32_t last = millis();
  while (millis() - last < MCU_REPLY_GAP_MS) {
    pumpUdp();                                  // keep messages moving meanwhile
    while (Serial.available()) {
      replyChar((char)Serial.read(), page);
      last = millis();
    }
    if (page.endsWith("</html>")) break;
    yield();
  }
  // A partial "#LT" start that never became a message is page text
  if (lineMode == AT_LINE_START)
    for (size_t i = 0; i < replyLen; i++) page += replyLine[i];

  if (page.length() < 10) {
    page = "<!DOCTYPE html><html>No reply from the MCU. Check the board.</html>";
  }
  return page;
}

static void handleWeb() {
  WiFiClient client = server.accept();
  if (!client) return;
  client.setTimeout(HTTP_HEADER_MS);

  // "GET /path HTTP/1.1", then headers up to an empty line
  String request = client.readStringUntil('\n');
  uint32_t t0 = millis();
  while (client.connected() && millis() - t0 < HTTP_HEADER_MS) {
    String header = client.readStringUntil('\n');
    if (header.length() <= 1) break;
  }

  int a = request.indexOf("GET /");
  int b = request.indexOf(" HTTP");
  String path = (a >= 0 && b > a) ? request.substring(a + 5, b) : "";

  if (path == "favicon.ico") {
    client.print("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    client.stop();
    return;
  }

  String page = askMcu(path);
  client.print("HTTP/1.1 200 OK\r\n"
               "Content-Type: text/html\r\n"
               "Cache-Control: no-store\r\n"
               "Connection: close\r\n"
               "Content-Length: ");
  client.print(page.length());
  client.print("\r\n\r\n");
  client.print(page);
  client.flush();
  client.stop();
}
#endif

///////////////////////////////////////////////////////////////////////////////

void setup() {
  Serial.begin(MCU_BAUD);
  WiFi.persistent(false);                       // don't wear out the flash

#if ROLE_HOST
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_NAME);                       // open network, 192.168.4.1
  server.begin();
#else
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NAME);
  otherIP    = IPAddress(192, 168, 4, 1);
  otherKnown = true;
#endif

  WiFi.setSleepMode(WIFI_NONE_SLEEP);           // low, steady message delay
  udp.begin(LINK_PORT);
}

void loop() {
  pumpMcu();
  pumpUdp();

#if ROLE_HOST
  handleWeb();
#else
  static uint32_t lastBeat = 0;
  if (WiFi.status() == WL_CONNECTED && millis() - lastBeat >= HEARTBEAT_MS) {
    lastBeat = millis();
    sendToOther(HEARTBEAT, strlen(HEARTBEAT));
  }
#endif

  setLink(heardOther && (millis() - lastHeard) < LINK_TIMEOUT_MS);
  yield();
}
