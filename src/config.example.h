#pragma once

// =============================================================
// SPOTIFY DECK - STANDALONE BAG CHARM CONFIGURATION TEMPLATE
// Copy this file to src/config.h and fill in your details.
// =============================================================

// 1. Wi-Fi Configuration
// Mobile hotspot details (for portable bag charm use):
#define WIFI_SSID_1 "YOUR_PHONE_HOTSPOT"
#define WIFI_PASS_1 "HOTSPOT_PASSWORD"

// Optional secondary network (home/office Wi-Fi):
#define WIFI_SSID_2 "YOUR_HOME_WIFI"
#define WIFI_PASS_2 "HOME_WIFI_PASSWORD"

// 2. Spotify API Credentials
// Run 'python3 get_token.py' to generate these automatically:
#define SPOTIFY_CLIENT_ID     "YOUR_SPOTIFY_CLIENT_ID"
#define SPOTIFY_CLIENT_SECRET "YOUR_SPOTIFY_CLIENT_SECRET"
#define SPOTIFY_REFRESH_TOKEN "YOUR_SPOTIFY_REFRESH_TOKEN"

// Precomputed Base64 for Basic Authorization (client_id:client_secret)
// Generated automatically by 'python3 get_token.py'
#define SPOTIFY_AUTH_BASIC    "BASE64_ENCODED_CLIENT_ID_AND_SECRET"
