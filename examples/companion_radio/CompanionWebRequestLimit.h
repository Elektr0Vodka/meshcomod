#pragma once

// Limits on an HTTP request that the library itself does not have. It keeps every query parameter and header in its
// own list nodes, and does that before any of our checks run. So this looks at the bytes first. Standard C++ only.

#include <stddef.h>
#include <stdint.h>

class CompanionWebRequestLimit {
public:
  static constexpr size_t MaxFirstLine = 128;     // with its \r. No route takes a query.
  static constexpr int MaxHeaders = 40;           // browsers send about 10 to 20
  static constexpr uint32_t MaxMillis = 10000;    // from the connection to the answer

  void begin(uint32_t now) {
    _started = now;
    _first_line = 0;
    _headers = 0;
    _in_first_line = _blank = true;
    _in_body = false;
  }

  // The next bytes of the connection. False: too much, reset it. Lines as in the library: they end in \n, and one
  // with only white space ends the headers. What follows is the body or is thrown away: it takes one request per
  // connection.
  bool take(const char* data, size_t len) {
    for (size_t i = 0; i < len && !_in_body; ++i) {
      const char c = data[i];
      if (_in_first_line) {
        if (c == '\n') _in_first_line = false;
        else if (++_first_line > MaxFirstLine) return false;
      } else if (c == '\n') {
        _in_body = _blank;
        _blank = true;
      } else if (_blank && !(c == ' ' || (c >= '\t' && c <= '\r'))) {
        _blank = false;
        if (++_headers > MaxHeaders) return false;
      }
    }
    return true;
  }

  bool late(uint32_t now) const { return now - _started > MaxMillis; }

private:
  uint32_t _started;
  size_t _first_line;
  int _headers;
  bool _in_first_line, _blank, _in_body;
};
