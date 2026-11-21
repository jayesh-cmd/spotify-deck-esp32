#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TJpg_Decoder.h>
#include <TFT_eSPI.h>
#include <base64.h>
#include "config.h"

// -------------------------------------------------------------
// SPOTIFY DECK - STANDALONE BAG CHARM EDITION
// Connects directly to Phone Hotspot / Wi-Fi
// Downloads song metadata & real album art from Spotify Web API
// -------------------------------------------------------------

TFT_eSPI tft = TFT_eSPI();
WiFiMulti wifiMulti;
WiFiClientSecure secureClient;

// Hardware Push Button Pins
#define PIN_BOOT_BTN   0   // On-board BOOT button: Play / Pause toggle
#define PIN_BTN_NEXT   13  // Next track
#define PIN_BTN_PREV   14  // Prev track
#define PIN_BTN_PLAY   27  // Play / Pause

// Apple / iOS Dark Palette (RGB565)
#define COLOR_BG            0x2124  // #202024 Deep Charcoal / Slate
#define COLOR_CARD_BG       0x2945  // #2C2C30 Card
#define COLOR_TEXT_WHITE    0xFFFF  // Crisp White
#define COLOR_TEXT_MUTED    0x8C71  // #8E8E93 iOS Secondary Grey
#define COLOR_BAR_BG        0x39E7  // #3A3A3C Progress bar background
#define COLOR_BAR_FILL      0xE71C  // #E5E5EA Bright Silver / White
#define COLOR_SPOTIFY_GREEN 0x1DB9  // Spotify Accent Green

// Layout (Landscape 160 x 128)
#define SCREEN_W 160
#define SCREEN_H 128

// Artwork Position & Size
#define ART_SIZE 68
#define ART_X 8
#define ART_Y 30
#define ART_RADIUS 6

// Right Content Column
#define RIGHT_X 84
#define RIGHT_W (SCREEN_W - RIGHT_X - 6) // ~70 px
#define RIGHT_CX (RIGHT_X + RIGHT_W / 2) // ~119 px

// Track State
struct TrackState {
  String title = "Not Playing";
  String artist = "Waiting";
  String album = "";
  String artUrl = "";
  int durationSec = 240;
  int progressSec = 0;
  bool isPlaying = false;
  bool hasArt = false;
  uint32_t lastLocalTick = 0;
} track;

// Button debounce
unsigned long lastBootPress = 0;
unsigned long lastNextPress = 0;
unsigned long lastPrevPress = 0;
unsigned long lastPlayPress = 0;
const unsigned long DEBOUNCE_MS = 400;

// Marquee scroll
int titleScrollOffset = 0;
unsigned long lastScrollTime = 0;
int scrollPauseCount = 0;
const int TITLE_WINDOW_CHARS = 9;

// Spotify API State
String accessToken = "";
unsigned long tokenExpiresAt = 0;
unsigned long lastPollTime = 0;
const unsigned long POLL_INTERVAL_MS = 2000; // Poll Spotify every 2 seconds

// TJpg_Decoder output callback
bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height()) return 0;
  tft.pushImage(x, y, w, h, bitmap);
  return 1;
}

// Clip the 4 corners of the album art to make it smoothly rounded
void roundArtworkCorners() {
  int x = ART_X;
  int y = ART_Y;
  int s = ART_SIZE;
  int r = ART_RADIUS;

  tft.fillRect(x, y, r, 1, COLOR_BG);
  tft.fillRect(x, y + 1, r - 1, 1, COLOR_BG);
  tft.fillRect(x, y + 2, r - 2, 1, COLOR_BG);
  tft.fillRect(x, y + 3, r - 3, 1, COLOR_BG);

  tft.fillRect(x + s - r, y, r, 1, COLOR_BG);
  tft.fillRect(x + s - r + 1, y + 1, r - 1, 1, COLOR_BG);
  tft.fillRect(x + s - r + 2, y + 2, r - 2, 1, COLOR_BG);
  tft.fillRect(x + s - r + 3, y + 3, r - 3, 1, COLOR_BG);

  tft.fillRect(x, y + s - 1, r, 1, COLOR_BG);
  tft.fillRect(x, y + s - 2, r - 1, 1, COLOR_BG);
  tft.fillRect(x, y + s - 3, r - 2, 1, COLOR_BG);
  tft.fillRect(x, y + s - 4, r - 3, 1, COLOR_BG);

  tft.fillRect(x + s - r, y + s - 1, r, 1, COLOR_BG);
  tft.fillRect(x + s - r + 1, y + s - 2, r - 1, 1, COLOR_BG);
  tft.fillRect(x + s - r + 2, y + s - 3, r - 2, 1, COLOR_BG);
  tft.fillRect(x + s - r + 3, y + s - 4, r - 3, 1, COLOR_BG);
}

// Draw default sleek placeholder art (vinyl record)
void drawDefaultArtwork() {
  tft.fillRoundRect(ART_X, ART_Y, ART_SIZE, ART_SIZE, ART_RADIUS, COLOR_CARD_BG);
  
  int cx = ART_X + ART_SIZE / 2;
  int cy = ART_Y + ART_SIZE / 2;
  tft.fillCircle(cx, cy, 24, 0x18C3);
  tft.drawCircle(cx, cy, 24, 0x31E7);
  tft.drawCircle(cx, cy, 16, 0x2124);
  tft.fillCircle(cx, cy, 7, 0x8C71);
  tft.fillCircle(cx, cy, 2, TFT_BLACK);
}

// Draw top icons (Subtle speaker & Wi-Fi indicator)
void drawTopIcons() {
  tft.fillRect(RIGHT_X, 10, RIGHT_W + 4, 12, COLOR_BG);

  // 1. Speaker icon
  int sx = 134;
  int sy = 12;
  tft.fillRect(sx, sy + 2, 3, 4, COLOR_TEXT_MUTED);
  tft.fillTriangle(sx + 3, sy + 2, sx + 3, sy + 5, sx + 6, sy + 1, COLOR_TEXT_MUTED);
  tft.fillTriangle(sx + 3, sy + 5, sx + 6, sy + 1, sx + 6, sy + 6, COLOR_TEXT_MUTED);
  tft.drawPixel(sx + 8, sy + 2, COLOR_TEXT_MUTED);
  tft.drawPixel(sx + 8, sy + 3, COLOR_TEXT_MUTED);
  tft.drawPixel(sx + 8, sy + 4, COLOR_TEXT_MUTED);
  tft.drawPixel(sx + 8, sy + 5, COLOR_TEXT_MUTED);

  // 2. Wi-Fi dot icon
  int wx = 150;
  int wy = 12;
  uint16_t wifiCol = (WiFi.status() == WL_CONNECTED) ? COLOR_SPOTIFY_GREEN : COLOR_TEXT_MUTED;
  tft.fillCircle(wx + 2, wy + 5, 2, wifiCol);
  tft.drawCircle(wx + 2, wy + 5, 4, wifiCol);
}

// Draw Song Title (clean, centered, with marquee scrolling if long)
void drawTrackTitle() {
  String fullTitle = track.title;
  String displayTitle = fullTitle;

  if (fullTitle.length() > TITLE_WINDOW_CHARS) {
    int maxOffset = fullTitle.length() - TITLE_WINDOW_CHARS;
    int curOffset = min(titleScrollOffset, maxOffset);
    displayTitle = fullTitle.substring(curOffset, curOffset + TITLE_WINDOW_CHARS);
  }

  tft.fillRect(RIGHT_X, 28, RIGHT_W + 6, 18, COLOR_BG);
  tft.setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
  
  int tw = tft.textWidth(displayTitle, 2);
  int tx = RIGHT_CX - (tw / 2);
  if (tx < RIGHT_X) tx = RIGHT_X;
  tft.drawString(displayTitle, tx, 28, 2);
}

// Draw Artist Name (clean, centered, muted grey)
void drawArtist() {
  tft.fillRect(RIGHT_X, 48, RIGHT_W + 6, 14, COLOR_BG);
  tft.setTextColor(COLOR_TEXT_MUTED, COLOR_BG);

  String displayArtist = track.artist;
  if (displayArtist.length() > 14) {
    displayArtist = displayArtist.substring(0, 13) + "..";
  }

  int tw = tft.textWidth(displayArtist, 1);
  int tx = RIGHT_CX - (tw / 2);
  if (tx < RIGHT_X) tx = RIGHT_X;
  tft.drawString(displayArtist, tx, 49, 1);
}

// Draw Media Controls: <<  || (or >)  >>
void drawControls() {
  int cy = 73;
  tft.fillRect(RIGHT_X, cy - 10, RIGHT_W + 6, 20, COLOR_BG);

  // 1. Rewind / Prev (<<)
  int px = 94;
  tft.fillTriangle(px + 4, cy - 5, px + 4, cy + 5, px, cy, COLOR_TEXT_WHITE);
  tft.fillTriangle(px + 9, cy - 5, px + 9, cy + 5, px + 5, cy, COLOR_TEXT_WHITE);

  // 2. Play / Pause
  int cx = RIGHT_CX;
  if (track.isPlaying) {
    tft.fillRoundRect(cx - 4, cy - 7, 3, 14, 1, COLOR_TEXT_WHITE);
    tft.fillRoundRect(cx + 2, cy - 7, 3, 14, 1, COLOR_TEXT_WHITE);
  } else {
    tft.fillTriangle(cx - 3, cy - 7, cx - 3, cy + 7, cx + 6, cy, COLOR_TEXT_WHITE);
  }

  // 3. Fast-forward / Next (>>)
  int nx = 140;
  tft.fillTriangle(nx, cy - 5, nx, cy + 5, nx + 4, cy, COLOR_TEXT_WHITE);
  tft.fillTriangle(nx + 5, cy - 5, nx + 5, cy + 5, nx + 9, cy, COLOR_TEXT_WHITE);
}

// Format seconds into M:SS or -M:SS
String formatTime(int sec, bool negative = false) {
  if (sec < 0) sec = 0;
  int m = sec / 60;
  int s = sec % 60;
  char buf[10];
  if (negative) {
    snprintf(buf, sizeof(buf), "-%d:%02d", m, s);
  } else {
    snprintf(buf, sizeof(buf), "%d:%02d", m, s);
  }
  return String(buf);
}

// Draw Progress Bar and Timers (Elapsed & -Remaining)
void drawProgress() {
  int barX = RIGHT_X + 2;
  int barY = 96;
  int barW = RIGHT_W - 4; // ~66 px
  int barH = 3;

  tft.fillRoundRect(barX, barY, barW, barH, 1, COLOR_BAR_BG);

  if (track.durationSec > 0) {
    int fillW = (track.progressSec * barW) / track.durationSec;
    if (fillW > barW) fillW = barW;
    if (fillW > 0) {
      tft.fillRoundRect(barX, barY, fillW, barH, 1, COLOR_BAR_FILL);
    }
  }

  tft.fillRect(barX - 2, 103, barW + 6, 12, COLOR_BG);
  tft.setTextColor(COLOR_TEXT_MUTED, COLOR_BG);

  tft.drawString(formatTime(track.progressSec), barX, 104, 1);

  int remainSec = track.durationSec - track.progressSec;
  if (remainSec < 0) remainSec = 0;
  String remStr = formatTime(remainSec, true);
  int rw = tft.textWidth(remStr, 1);
  tft.drawString(remStr, barX + barW - rw, 104, 1);
}

// Render complete standby / player UI
void renderFullUI() {
  tft.fillScreen(COLOR_BG);
  if (!track.hasArt) {
    drawDefaultArtwork();
  }
  drawTopIcons();
  titleScrollOffset = 0;
  scrollPauseCount = 0;
  drawTrackTitle();
  drawArtist();
  drawControls();
  drawProgress();
}

// Download JPEG album art from URL and draw on screen
void downloadAndDrawArtwork(const String& url) {
  if (url.length() == 0) {
    track.hasArt = false;
    drawDefaultArtwork();
    return;
  }

  Serial.println("[Art] Downloading JPEG: " + url);
  HTTPClient http;
  http.setTimeout(8000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  http.begin(secureClient, url);
  int httpCode = http.GET();

  if (httpCode == 200) {
    int len = http.getSize();
    if (len > 0 && len < 24000) {
      uint8_t* buf = (uint8_t*)malloc(len);
      if (buf) {
        WiFiClient* stream = http.getStreamPtr();
        int bytesRead = 0;
        unsigned long startWait = millis();
        while (bytesRead < len && (millis() - startWait < 4000)) {
          if (stream->available()) {
            int r = stream->readBytes((char*)(buf + bytesRead), len - bytesRead);
            if (r > 0) bytesRead += r;
          } else {
            delay(5);
          }
        }

        if (bytesRead >= len) {
          tft.fillRoundRect(ART_X, ART_Y, ART_SIZE, ART_SIZE, ART_RADIUS, COLOR_CARD_BG);
          TJpgDec.drawJpg(ART_X + 2, ART_Y + 2, buf, len);
          roundArtworkCorners();
          track.hasArt = true;
          Serial.println("[Art] Successfully rendered album cover!");
        }
        free(buf);
      }
    }
  } else {
    Serial.printf("[Art] Failed, HTTP: %d\n", httpCode);
    track.hasArt = false;
    drawDefaultArtwork();
  }
  http.end();
}

// Refresh Spotify Access Token using the stored Refresh Token
bool refreshSpotifyToken() {
  Serial.println("[Spotify] Refreshing Access Token...");
  secureClient.stop(); // Clean any stale connection

  HTTPClient http;
  http.setTimeout(15000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  http.begin(secureClient, "https://accounts.spotify.com/api/token");
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.addHeader("Authorization", "Basic " SPOTIFY_AUTH_BASIC);

  String body = "grant_type=refresh_token&refresh_token=" + String(SPOTIFY_REFRESH_TOKEN) + "&client_id=" + String(SPOTIFY_CLIENT_ID);
  int httpCode = http.POST(body);

  if (httpCode == 200) {
    String payload = http.getString();
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload);
    if (!err) {
      accessToken = doc["access_token"].as<String>();
      int expiresIn = doc["expires_in"] | 3600;
      tokenExpiresAt = millis() + (expiresIn - 120) * 1000UL; // Refresh 2m before expiry
      Serial.println("[Spotify] New Access Token ready!");
      http.end();
      return true;
    }
  }
  Serial.printf("[Spotify] Refresh failed, HTTP %d\n", httpCode);
  http.end();
  return false;
}

// Poll Spotify currently playing endpoint
void pollSpotify() {
  if (WiFi.status() != WL_CONNECTED) return;

  // Refresh token if needed
  if (accessToken.length() == 0 || millis() >= tokenExpiresAt) {
    static unsigned long lastRefreshAttempt = 0;
    if (accessToken.length() == 0 && millis() - lastRefreshAttempt < 10000) {
      return; // Backoff: wait at least 10s before retrying
    }
    lastRefreshAttempt = millis();
    if (!refreshSpotifyToken()) return;
  }

  HTTPClient http;
  http.setTimeout(8000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  http.begin(secureClient, "https://api.spotify.com/v1/me/player");
  http.addHeader("Authorization", "Bearer " + accessToken);

  int httpCode = http.GET();

  if (httpCode != 200 && httpCode != 204) {
    Serial.printf("[Spotify] Poll response: %d\n", httpCode);
  }

  if (httpCode == 204) {
    // Nothing currently playing
    if (track.title != "Not Playing") {
      track.title = "Not Playing";
      track.artist = "Waiting";
      track.isPlaying = false;
      track.hasArt = false;
      track.artUrl = "";
      renderFullUI();
    }
  } else if (httpCode == 200) {
    WiFiClient* stream = http.getStreamPtr();
    JsonDocument doc;
    JsonDocument filter;
    filter["is_playing"] = true;
    filter["progress_ms"] = true;
    filter["item"]["name"] = true;
    filter["item"]["duration_ms"] = true;
    filter["item"]["artists"][0]["name"] = true;
    filter["item"]["album"]["name"] = true;
    filter["item"]["album"]["images"][2]["url"] = true;
    filter["item"]["album"]["images"][1]["url"] = true;
    filter["item"]["album"]["images"][0]["url"] = true;

    DeserializationError err = deserializeJson(doc, *stream, DeserializationOption::Filter(filter));
    if (!err) {
      String newTitle = doc["item"]["name"] | "Unknown Track";
      String newArtist = doc["item"]["artists"][0]["name"] | "Unknown Artist";
      String newAlbum = doc["item"]["album"]["name"] | "";
      int newDuration = (doc["item"]["duration_ms"] | 240000) / 1000;
      int newProgress = (doc["progress_ms"] | 0) / 1000;
      bool newIsPlaying = doc["is_playing"] | false;

      // Select 64x64 thumbnail if available, or larger
      String newArtUrl = "";
      if (doc["item"]["album"]["images"][2]["url"]) {
        newArtUrl = doc["item"]["album"]["images"][2]["url"].as<String>();
      } else if (doc["item"]["album"]["images"][1]["url"]) {
        newArtUrl = doc["item"]["album"]["images"][1]["url"].as<String>();
      } else if (doc["item"]["album"]["images"][0]["url"]) {
        newArtUrl = doc["item"]["album"]["images"][0]["url"].as<String>();
      }

      bool trackChanged = (newTitle != track.title || newArtist != track.artist);
      bool artChanged = (newArtUrl != track.artUrl);
      bool stateChanged = (newIsPlaying != track.isPlaying);

      track.title = newTitle;
      track.artist = newArtist;
      track.album = newAlbum;
      track.durationSec = newDuration;
      track.progressSec = newProgress;
      track.isPlaying = newIsPlaying;
      track.lastLocalTick = millis();

      if (trackChanged) {
        Serial.printf("[Track] '%s' - %s\n", track.title.c_str(), track.artist.c_str());
        titleScrollOffset = 0;
        scrollPauseCount = 0;
        drawTrackTitle();
        drawArtist();
        drawControls();
        drawProgress();

        if (artChanged) {
          track.artUrl = newArtUrl;
          downloadAndDrawArtwork(newArtUrl);
        }
      } else {
        if (stateChanged) drawControls();
        drawProgress();
      }
    }
  } else if (httpCode == 401) {
    // Token expired, force refresh next loop
    accessToken = "";
  }
  http.end();
}

// Send playback command to Spotify (play, pause, next, previous)
void sendSpotifyCommand(const char* endpoint, const char* method) {
  if (WiFi.status() != WL_CONNECTED || accessToken.length() == 0) return;

  HTTPClient http;
  http.setTimeout(5000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  String url = String("https://api.spotify.com/v1/me/player/") + endpoint;
  http.begin(secureClient, url);
  http.addHeader("Authorization", "Bearer " + accessToken);
  http.addHeader("Content-Length", "0");

  if (strcmp(method, "PUT") == 0) {
    http.sendRequest("PUT", "");
  } else if (strcmp(method, "POST") == 0) {
    http.POST("");
  }
  http.end();
}

// Check push buttons (BOOT button on GPIO 0 toggles Play/Pause)
void checkButtons() {
  unsigned long now = millis();

  // 1. BOOT Button (GPIO 0, active LOW) -> Play/Pause
  if (digitalRead(PIN_BOOT_BTN) == LOW) {
    if (now - lastBootPress > DEBOUNCE_MS) {
      lastBootPress = now;
      if (track.isPlaying) {
        sendSpotifyCommand("pause", "PUT");
      } else {
        sendSpotifyCommand("play", "PUT");
      }
      track.isPlaying = !track.isPlaying;
      drawControls();
    }
  }

  // 2. Next Button (GPIO 13, active LOW)
  if (digitalRead(PIN_BTN_NEXT) == LOW) {
    if (now - lastNextPress > DEBOUNCE_MS) {
      lastNextPress = now;
      sendSpotifyCommand("next", "POST");
      delay(300);
      pollSpotify();
    }
  }

  // 3. Prev Button (GPIO 14, active LOW)
  if (digitalRead(PIN_BTN_PREV) == LOW) {
    if (now - lastPrevPress > DEBOUNCE_MS) {
      lastPrevPress = now;
      sendSpotifyCommand("previous", "POST");
      delay(300);
      pollSpotify();
    }
  }
}

void setup() {
  Serial.begin(115200);

  // Configure button pins with internal pullups
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  pinMode(PIN_BTN_NEXT, INPUT_PULLUP);
  pinMode(PIN_BTN_PREV, INPUT_PULLUP);
  pinMode(PIN_BTN_PLAY, INPUT_PULLUP);

  // Initialize display
  tft.init();
  tft.setRotation(1); // Landscape 160x128 (optimal left viewing angle)
  tft.fillScreen(COLOR_BG);

  // Initialize TJpg_Decoder
  TJpgDec.setJpgScale(1);
  TJpgDec.setSwapBytes(true);
  TJpgDec.setCallback(tft_output);

  // Render clean Now Playing standby layout immediately
  renderFullUI();

  // Configure Wi-Fi networks (Phone Hotspot + optional Home Wi-Fi)
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false); // CRITICAL: Disable modem sleep to keep 3.3V voltage completely stable
  WiFi.setTxPower(WIFI_POWER_8_5dBm); // CRITICAL: Cap TX power to eliminate current spikes that crash TFT charge pump!
  wifiMulti.addAP(WIFI_SSID_1, WIFI_PASS_1);
  wifiMulti.addAP(WIFI_SSID_2, WIFI_PASS_2);

  // SSL Client configuration
  secureClient.setInsecure();
  secureClient.setTimeout(15);

  Serial.println("[Wi-Fi] Connecting...");
  int attempts = 0;
  while (wifiMulti.run() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[Wi-Fi] Connected! IP: " + WiFi.localIP().toString());
    drawTopIcons(); // Updates Wi-Fi dot to green
    refreshSpotifyToken();
    pollSpotify();
  } else {
    Serial.println("\n[Wi-Fi] Still connecting in background...");
  }
}

void loop() {
  // Check Wi-Fi without spamming the radio or scanning constantly
  if (WiFi.status() != WL_CONNECTED) {
    static unsigned long lastWifiCheck = 0;
    if (millis() - lastWifiCheck > 4000) {
      lastWifiCheck = millis();
      wifiMulti.run();
      drawTopIcons();
    }
    delay(50);
    return;
  }

  // 1. Check hardware buttons
  checkButtons();

  // 2. Poll Spotify periodically (every 2 seconds)
  unsigned long now = millis();
  if (now - lastPollTime >= POLL_INTERVAL_MS) {
    lastPollTime = now;
    pollSpotify();
  }

  // 3. Smooth Marquee scrolling for long titles
  if (track.isPlaying && track.title.length() > TITLE_WINDOW_CHARS) {
    if (now - lastScrollTime >= 350) {
      lastScrollTime = now;
      int maxOffset = track.title.length() - TITLE_WINDOW_CHARS;
      
      if (titleScrollOffset == 0 && scrollPauseCount < 4) {
        scrollPauseCount++;
      } else if (titleScrollOffset >= maxOffset && scrollPauseCount < 8) {
        scrollPauseCount++;
      } else {
        titleScrollOffset++;
        if (titleScrollOffset > maxOffset) {
          titleScrollOffset = 0;
          scrollPauseCount = 0;
        }
        drawTrackTitle();
      }
    }
  }

  // 4. Local timeline interpolation (ticks progress every 1s when playing)
  if (track.isPlaying) {
    if (now - track.lastLocalTick >= 1000) {
      track.lastLocalTick = now;
      if (track.progressSec < track.durationSec) {
        track.progressSec++;
        drawProgress();
      }
    }
  }

  delay(20);
}
