// WiFi, the clock and HTTPS for Workshop Cardputer. The computer is already online, so
// there's one open network to join, and downloads go out through libcurl.
#include <curl/curl.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "platform/clock.h"
#include "platform/http_fetch.h"
#include "platform/wifi.h"

namespace platform {
namespace {

constexpr const char* kNetworkName = "This computer";
bool gStarted = false;
bool gConnected = false;

}  // namespace

// ---- WiFi ----

esp_err_t wifiStart() {
  gStarted = true;
  return ESP_OK;
}

void wifiStop() {
  gStarted = false;
  gConnected = false;
}

bool wifiStarted() { return gStarted; }

int wifiScan(WifiNetwork* out, int capacity) {
  if (!gStarted || capacity < 1) return 0;
  std::this_thread::sleep_for(std::chrono::milliseconds(800));  // a scan takes a moment
  std::snprintf(out[0].ssid, sizeof(out[0].ssid), "%s", kNetworkName);
  out[0].rssi = -48;
  out[0].open = true;
  return 1;
}

WifiFailure wifiConnect(const char* ssid, const char*, int, uint32_t) {
  if (!gStarted) return WifiFailure::Other;
  std::this_thread::sleep_for(std::chrono::milliseconds(600));
  if (std::strcmp(ssid, kNetworkName) != 0) return WifiFailure::NotFound;
  gConnected = true;
  return WifiFailure::None;
}

void wifiDisconnect() { gConnected = false; }
bool wifiConnected() { return gConnected; }

void wifiSsid(char* out, int size) {
  std::snprintf(out, static_cast<size_t>(size), "%s", gConnected ? kNetworkName : "");
}

int wifiRssi() { return gConnected ? -48 : 0; }

// ---- The clock ----

// The computer's clock is set already.
bool clockSyncFromNetwork(uint32_t) { return true; }
bool clockIsSet() { return true; }

// ---- HTTPS ----

namespace {

struct Fetch {
  CURL* curl = nullptr;
  HttpResult result;
  HttpStart start = nullptr;
  HttpSink sink = nullptr;
  void* context = nullptr;
  bool started = false;
  bool stopped = false;  // by the start callback or the sink
};

// Called once the final response's headers are in, as the board's client does.
bool begin(Fetch& f) {
  f.started = true;
  long status = 0;
  curl_easy_getinfo(f.curl, CURLINFO_RESPONSE_CODE, &status);
  f.result.status = static_cast<int>(status);
  curl_off_t length = -1;
  curl_easy_getinfo(f.curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length);
  f.result.contentLength = length;
  if (f.start && !f.start(f.result, f.context)) {
    f.stopped = true;
    return false;
  }
  return true;
}

size_t onHeader(char* text, size_t, size_t length, void* user) {
  Fetch& f = *static_cast<Fetch*>(user);
  const std::string line(text, length);
  if (line.rfind("HTTP/", 0) == 0) {
    f.result.etag[0] = '\0';  // a new response, after a redirect
  } else if (line.size() > 5 && strncasecmp(line.c_str(), "etag:", 5) == 0) {
    std::string value = line.substr(5);
    value.erase(0, value.find_first_not_of(" \t"));
    value.erase(value.find_last_not_of(" \t\r\n") + 1);
    std::snprintf(f.result.etag, sizeof(f.result.etag), "%s", value.c_str());
  } else if (line == "\r\n" || line == "\n") {
    long status = 0;
    curl_easy_getinfo(f.curl, CURLINFO_RESPONSE_CODE, &status);
    const bool redirect = status >= 300 && status < 400 && status != 304;
    if (!redirect && !f.started && !begin(f)) return 0;
  }
  return length;
}

size_t onBody(char* data, size_t, size_t length, void* user) {
  Fetch& f = *static_cast<Fetch*>(user);
  if (!f.started && !begin(f)) return 0;
  if (f.result.status != 200) return length;  // only a 200's body goes to the sink
  if (f.sink && !f.sink(reinterpret_cast<const uint8_t*>(data), static_cast<int>(length), f.context)) {
    f.stopped = true;
    return 0;
  }
  f.result.received += static_cast<int64_t>(length);
  return length;
}

}  // namespace

HttpResult httpGet(const char* url, const char* ifNoneMatch, HttpStart start, HttpSink sink,
                   void* context, uint32_t timeoutMs) {
  Fetch f;
  f.start = start;
  f.sink = sink;
  f.context = context;
  if (std::strncmp(url, "https://", 8) != 0) {
    f.result.err = ESP_ERR_INVALID_ARG;
    return f.result;
  }
  static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
  f.curl = ready ? curl_easy_init() : nullptr;
  if (!f.curl) {
    f.result.err = ESP_ERR_NO_MEM;
    return f.result;
  }
  curl_slist* headers = nullptr;
  if (ifNoneMatch && ifNoneMatch[0]) {
    headers = curl_slist_append(headers, (std::string("If-None-Match: ") + ifNoneMatch).c_str());
  }
  curl_easy_setopt(f.curl, CURLOPT_URL, url);
  curl_easy_setopt(f.curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(f.curl, CURLOPT_FOLLOWLOCATION, 1L);
  // Redirects may only stay on https, as on the board.
#if LIBCURL_VERSION_NUM >= 0x075500
  curl_easy_setopt(f.curl, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(f.curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
  curl_easy_setopt(f.curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
  curl_easy_setopt(f.curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
  curl_easy_setopt(f.curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(timeoutMs));
  // The board's timeout is for each read, so this gives up after that long with nothing.
  curl_easy_setopt(f.curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
  curl_easy_setopt(f.curl, CURLOPT_LOW_SPEED_TIME, static_cast<long>((timeoutMs + 999) / 1000));
  curl_easy_setopt(f.curl, CURLOPT_HEADERFUNCTION, onHeader);
  curl_easy_setopt(f.curl, CURLOPT_HEADERDATA, &f);
  curl_easy_setopt(f.curl, CURLOPT_WRITEFUNCTION, onBody);
  curl_easy_setopt(f.curl, CURLOPT_WRITEDATA, &f);
  const CURLcode code = curl_easy_perform(f.curl);
  if (code == CURLE_OK && !f.started) begin(f);  // a response with no body
  if (f.stopped) {
    f.result.err = ESP_FAIL;
  } else if (code == CURLE_OPERATION_TIMEDOUT) {
    f.result.err = ESP_ERR_TIMEOUT;
  } else if (code != CURLE_OK) {
    f.result.err = ESP_ERR_INVALID_RESPONSE;
  }
  curl_slist_free_all(headers);
  curl_easy_cleanup(f.curl);
  return f.result;
}

}  // namespace platform
