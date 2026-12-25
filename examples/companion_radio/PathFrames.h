#pragma once

#include <Packet.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Companion frames and traces that carry a path. A path length byte is encoded: the
// low 6 bits are the hop count, the top 2 bits the hash size minus one (see
// mesh::Packet::isValidPathLen), so it is never a byte count. Apps get that same
// byte, followed by hops * hash size path bytes. Header-only, so it runs on `native`
// (test/test_path_frames).
namespace PathFrames {

  // Hops in an encoded path length byte.
  inline uint8_t hopCount(uint8_t path_len) { return path_len & 63; }

  // Write `path_len` and its path bytes to `dest`. Returns the bytes written, or 0
  // when the encoding is not valid or `room` is too small (nothing written then).
  inline size_t writePathField(uint8_t* dest, size_t room, const uint8_t* path, uint8_t path_len) {
    if (!mesh::Packet::isValidPathLen(path_len)) return 0;
    const size_t byte_len = (size_t)hopCount(path_len) * ((path_len >> 6) + 1);
    if (1 + byte_len > room) return 0;
    dest[0] = path_len;
    return 1 + mesh::Packet::writePath(&dest[1], path, path_len);
  }

  // code, reserved, 6-byte pub key prefix, out path, in path. Returns the frame
  // length, or 0 when a path is not valid or the frame would exceed `max_len`.
  inline size_t encodeDiscovery(uint8_t* frame, size_t max_len, uint8_t code, const uint8_t* pub_key,
                                const uint8_t* out_path, uint8_t out_path_len,
                                const uint8_t* in_path, uint8_t in_path_len) {
    if (max_len < 8) return 0;
    size_t i = 0;
    frame[i++] = code;
    frame[i++] = 0;  // reserved
    memcpy(&frame[i], pub_key, 6);
    i += 6;
    size_t n = writePathField(&frame[i], max_len - i, out_path, out_path_len);
    if (n == 0) return 0;
    i += n;
    n = writePathField(&frame[i], max_len - i, in_path, in_path_len);
    if (n == 0) return 0;
    return i + n;
  }

  // code, 4-byte receive time, path. Returns the frame length, or 0 as above.
  inline size_t encodeAdvertPath(uint8_t* frame, size_t max_len, uint8_t code, uint32_t recv_timestamp,
                                 const uint8_t* path, uint8_t path_len) {
    if (max_len < 5) return 0;
    frame[0] = code;
    memcpy(&frame[1], &recv_timestamp, 4);
    size_t n = writePathField(&frame[5], max_len - 5, path, path_len);
    return n == 0 ? 0 : 5 + n;
  }

  // Offset of the payload in a raw received packet: header, 4 bytes of transport codes
  // on the two transport route types, path length, path (see mesh::Packet::readFrom).
  // Returns -1 when the path encoding is not valid or no payload byte is left.
  inline int payloadOffset(const uint8_t* raw, int len) {
    if (len < 1) return -1;
    const uint8_t route = raw[0] & PH_ROUTE_MASK;
    const bool has_codes = route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT;
    const int path_pos = has_codes ? 5 : 1;
    if (path_pos >= len) return -1;
    const uint8_t path_len = raw[path_pos];
    if (!mesh::Packet::isValidPathLen(path_len)) return -1;
    const int offset = path_pos + 1 + hopCount(path_len) * ((path_len >> 6) + 1);
    return offset < len ? offset : -1;
  }

  // TRACE does not use the path length encoding: its flags hold log2 of the hash size
  // (1, 2 or 4 bytes) and the hops are plain bytes.
  inline uint8_t traceHashSize(uint8_t flags) { return 1 << (flags & 0x03); }

  // Flags of a one-hop TRACE to a node whose whole key is known, for path hash mode
  // 0, 1 or 2 (1, 2 or 3 byte paths). Mode 2 traces with 4 bytes; an unknown mode
  // with 1.
  inline uint8_t pingTraceFlags(uint8_t path_hash_mode) { return path_hash_mode <= 2 ? path_hash_mode : 0; }

  // Build the hop list of a TRACE along `path`, and its `flags`. There is no 3-byte size, so 3-byte hops are cut to their first 2,
  // which the repeaters still match. `dest` needs MAX_PATH_SIZE bytes. Returns the
  // byte count, or 0 when the path has no hops or is not valid.
  inline uint8_t buildTraceRoute(uint8_t* dest, const uint8_t* path, uint8_t path_len, uint8_t& flags) {
    if (!mesh::Packet::isValidPathLen(path_len)) return 0;
    const uint8_t hash_size = (path_len >> 6) + 1;
    flags = hash_size == 1 ? 0 : 1;
    const uint8_t trace_size = traceHashSize(flags);
    uint8_t n = 0;
    for (uint8_t hop = 0; hop < hopCount(path_len); hop++) {
      memcpy(&dest[n], &path[hop * hash_size], trace_size);
      n += trace_size;
    }
    return n;
  }

}
