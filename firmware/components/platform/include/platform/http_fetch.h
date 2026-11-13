#pragma once
#include <cstdint>

#include "esp_err.h"

namespace platform {

// One HTTPS GET, streamed, after Espressif's esp_http_client example: open, fetch the
// headers, read the body in a loop, with the built-in certificate bundle checking the
// server. For files far bigger than memory, so the body goes to a callback a piece at a
// time. Waits for its answer; call it from a worker task.
struct HttpResult {
  esp_err_t err = ESP_OK;      // a connection or TLS failure, or ESP_FAIL when the sink stopped it
  int status = 0;              // the HTTP status: 200, 304, 404...
  int64_t contentLength = -1;  // what the server said the body's size is, or -1
  int64_t received = 0;        // body bytes handed to the sink
  char etag[72] = "";          // the response's ETag, quotes and all, or ""
  bool ok() const { return err == ESP_OK && status == 200; }
  bool notModified() const { return err == ESP_OK && status == 304; }
};

// Given each piece of the body. Return false to stop the download.
using HttpSink = bool (*)(const uint8_t* data, int length, void* context);
// Called once, after the headers and before any of the body, with the result so far
// (status, contentLength, etag). Return false to stop before the body. May be null.
using HttpStart = bool (*)(const HttpResult& soFar, void* context);

// Fetches `url`, which must start with "https://". Follows redirects. `ifNoneMatch`, when
// not null or empty, is sent as If-None-Match, so a server with nothing new answers 304
// and no body. The sink is only called for a 200.
HttpResult httpGet(const char* url, const char* ifNoneMatch, HttpStart start, HttpSink sink,
                   void* context, uint32_t timeoutMs = 15000);

}  // namespace platform
