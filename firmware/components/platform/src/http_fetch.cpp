#include "platform/http_fetch.h"

#include <strings.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

namespace platform {
namespace {

constexpr const char* kTag = "http";
constexpr int kBodyBytes = 4096;
// GitHub's response headers are long.
constexpr int kRxBufferBytes = 2048;
constexpr int kTxBufferBytes = 1024;
constexpr int kMaxRedirects = 5;

// What the header callback fills in, for one request.
struct Seen {
  char etag[sizeof(HttpResult::etag)] = "";
  char location[12] = "";  // just the start, to check where a redirect goes
};

esp_err_t onEvent(esp_http_client_event_t* event) {
  if (event->event_id != HTTP_EVENT_ON_HEADER || !event->header_key || !event->header_value) {
    return ESP_OK;
  }
  auto* seen = static_cast<Seen*>(event->user_data);
  if (!strcasecmp(event->header_key, "ETag")) {
    std::snprintf(seen->etag, sizeof(seen->etag), "%s", event->header_value);
  } else if (!strcasecmp(event->header_key, "Location")) {
    std::snprintf(seen->location, sizeof(seen->location), "%s", event->header_value);
  }
  return ESP_OK;
}

bool startsWithHttps(const char* url) { return !strncasecmp(url, "https://", 8); }

bool isRedirect(int status) {
  return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

// A redirect may stay on https or be relative to the current server, but never leave https.
bool redirectAllowed(const char* location) {
  if (startsWithHttps(location)) return true;
  return location[0] == '/' && location[1] != '/';
}

}  // namespace

HttpResult httpGet(const char* url, const char* ifNoneMatch, HttpStart start, HttpSink sink,
                   void* context, uint32_t timeoutMs) {
  HttpResult result;
  if (!url || !startsWithHttps(url) || !sink) {
    result.err = ESP_ERR_INVALID_ARG;
    return result;
  }

  Seen seen;
  esp_http_client_config_t config = {};
  config.url = url;
  config.timeout_ms = static_cast<int>(timeoutMs);
  config.buffer_size = kRxBufferBytes;
  config.buffer_size_tx = kTxBufferBytes;
  config.keep_alive_enable = false;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.event_handler = onEvent;
  config.user_data = &seen;
  esp_http_client_handle_t client = esp_http_client_init(&config);
  auto* body = static_cast<uint8_t*>(std::malloc(kBodyBytes));
  if (!client || !body) {
    if (client) esp_http_client_cleanup(client);
    std::free(body);
    result.err = ESP_ERR_NO_MEM;
    return result;
  }
  if (ifNoneMatch && ifNoneMatch[0]) esp_http_client_set_header(client, "If-None-Match", ifNoneMatch);

  // esp_http_client_open leaves redirects to us: the client only follows them inside
  // esp_http_client_perform.
  for (int hop = 0;; hop++) {
    seen = Seen();
    result.err = esp_http_client_open(client, 0);
    if (result.err != ESP_OK) break;
    int64_t length = esp_http_client_fetch_headers(client);
    if (length < 0) {
      result.err = ESP_ERR_HTTP_FETCH_HEADER;
      break;
    }
    result.status = esp_http_client_get_status_code(client);
    result.contentLength = length > 0 ? length : -1;
    if (!isRedirect(result.status)) break;

    if (hop >= kMaxRedirects) {
      result.err = ESP_ERR_HTTP_MAX_REDIRECT;
      break;
    }
    if (!redirectAllowed(seen.location)) {
      result.err = ESP_ERR_INVALID_ARG;
      break;
    }
    esp_http_client_close(client);
    result.err = esp_http_client_set_redirection(client);
    if (result.err != ESP_OK) break;
  }

  if (result.err == ESP_OK) {
    std::snprintf(result.etag, sizeof(result.etag), "%s", seen.etag);
    ESP_LOGI(kTag, "status %d", result.status);
  } else {
    ESP_LOGW(kTag, "request failed: %s", esp_err_to_name(result.err));
  }

  // Only a 200 has a body worth keeping; anything else is closed without reading it.
  if (result.err == ESP_OK && result.status == 200) {
    if (start && !start(result, context)) {
      result.err = ESP_FAIL;
    }
    while (result.err == ESP_OK) {
      int got = esp_http_client_read(client, reinterpret_cast<char*>(body), kBodyBytes);
      if (got < 0) {
        result.err = ESP_ERR_HTTP_CONNECTION_CLOSED;
        break;
      }
      if (got == 0) {
        // Zero is the end of the body, unless the connection dropped part way.
        if (!esp_http_client_is_complete_data_received(client)) {
          result.err = ESP_ERR_HTTP_CONNECTION_CLOSED;
        }
        break;
      }
      result.received += got;
      if (!sink(body, got, context)) {
        result.err = ESP_FAIL;
        break;
      }
    }
  }

  esp_http_client_close(client);
  esp_http_client_cleanup(client);
  std::free(body);
  return result;
}

}  // namespace platform
