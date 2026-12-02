#pragma once
#include <alpaca/detail/output_container.h>
#include <cstdint>
#include <utility>
#include <vector>

namespace alpaca {

namespace detail {

template <typename T> bool CHECK_BIT(T &value, uint8_t pos) {
  return ((value) & (T{1} << (pos)));
}

template <typename T> void SET_BIT(T &value, uint8_t pos) {
  value = value | T{1} << pos;
}

template <typename T> void RESET_BIT(T &value, uint8_t pos) {
  value = value & ~(T{1} << pos);
}

template <typename int_t, typename Container>
bool encode_varint_firstbyte_6(int_t &value, Container &output,
                               std::size_t &byte_index) {
  uint8_t octet = 0;
  if (value < 0) {
    value *= -1;
    SET_BIT(octet, 7);
  }
  // While more than 7 bits of data are left, occupy the last output byte
  // and set the next byte flag
  if (value > 63) {
    // Set the next byte flag
    octet |= ((uint8_t)(value & 63)) | 64;
    append(octet, output, byte_index);
    return true; // multibyte
  } else {
    octet |= ((uint8_t)(value & 63));
    append(octet, output, byte_index);
    return false; // no more bytes needed
  }
}

template <typename int_t, typename Container>
void encode_varint_6(int_t value, Container &output, std::size_t &byte_index) {
  // While more than 7 bits of data are left, occupy the last output byte
  // and set the next byte flag
  while (value > 63) {
    // Set the next byte flag
    append(((uint8_t)(value & 63)) | 64, output, byte_index);
    // Remove the seven bits we just wrote
    value >>= 6;
  }
  append(((uint8_t)value) & 63, output, byte_index);
}

template <typename int_t, typename Container>
typename std::enable_if<!std::is_same_v<Container, std::ifstream>, int_t>::type
decode_varint_firstbyte_6(Container &input, std::size_t &current_index,
                          std::size_t end_index, bool &complete,
                          bool &negative, bool &multibyte) {
  int octet = 0;
  if (current_index >= end_index) {
    complete = false;
    return 0;
  }
  int_t current = input[current_index];
  if (CHECK_BIT(current, 7)) {
    // negative number
    RESET_BIT(current, 7);
    negative = true;
  }
  if (CHECK_BIT(current, 6)) {
    RESET_BIT(current, 6);
    multibyte = true;
  }

  octet |= input[current_index++] & 63;
  return static_cast<int_t>(octet);
}

template <typename int_t, typename Container>
typename std::enable_if<std::is_same_v<Container, std::ifstream>, int_t>::type
decode_varint_firstbyte_6(Container &input, std::size_t &current_index,
                          std::size_t end_index, bool &complete,
                          bool &negative, bool &multibyte) {
  int octet = 0;

  // read byte from file stream
  char current_byte = 0;
  if (current_index >= end_index || !input.read(&current_byte, 1)) {
    complete = false;
    return 0;
  }
  uint8_t byte = static_cast<uint8_t>(current_byte);

  int_t current = byte;
  if (CHECK_BIT(current, 7)) {
    // negative number
    RESET_BIT(current, 7);
    negative = true;
  }
  if (CHECK_BIT(current, 6)) {
    RESET_BIT(current, 6);
    multibyte = true;
  }

  octet |= byte & 63;
  current_index += 1;
  return static_cast<int_t>(octet);
}

template <typename int_t, typename Container>
typename std::enable_if<!std::is_same_v<Container, std::ifstream>, int_t>::type
decode_varint_6(Container &input, std::size_t &current_index) {
  int_t ret = 0;
  // each byte only carries 6 payload bits, so more bytes than sizeof(int_t)
  // may be needed to cover the full range of the type
  constexpr std::size_t max_bytes = (sizeof(int_t) * 8 + 5) / 6;
  for (std::size_t i = 0; i < max_bytes; ++i) {
    ret |= (static_cast<int_t>(input[current_index + i] & 63)) << (6 * i);
    // If the next-byte flag is set
    if (!(input[current_index + i] & 64)) {
      current_index += i + 1;
      break;
    }
  }
  return ret;
}

// ifstream version
template <typename int_t, typename Container>
typename std::enable_if<std::is_same_v<Container, std::ifstream>, int_t>::type
decode_varint_6(Container &input, std::size_t &current_index) {
  int_t ret = 0;
  // each byte only carries 6 payload bits, so more bytes than sizeof(int_t)
  // may be needed to cover the full range of the type
  constexpr std::size_t max_bytes = (sizeof(int_t) * 8 + 5) / 6;
  for (std::size_t i = 0; i < max_bytes; ++i) {

    // read byte from file stream
    char current_byte;
    input.read(&current_byte, 1);
    uint8_t byte = static_cast<uint8_t>(current_byte);

    ret |= (static_cast<int_t>(byte & 63)) << (6 * i);
    // If the next-byte flag is set
    if (!(byte & 64)) {
      current_index += i + 1;
      break;
    }
  }
  return ret;
}

template <typename int_t, typename Container>
void encode_varint_7(int_t value, Container &output, std::size_t &byte_index) {
  if (value < 0) {
    value *= 1;
  }
  // While more than 7 bits of data are left, occupy the last output byte
  // and set the next byte flag
  while (value > 127) {
    //|128: Set the next byte flag
    append(((uint8_t)(value & 127)) | 128, output, byte_index);
    // Remove the seven bits we just wrote
    value >>= 7;
  }
  append(((uint8_t)value) & 127, output, byte_index);
}

template <typename int_t, typename Container>
typename std::enable_if<!std::is_same_v<Container, std::ifstream>, int_t>::type
decode_varint_7(Container &input, std::size_t &current_index,
                std::size_t end_index, bool &complete) {
  int_t ret = 0;
  // each byte only carries 7 payload bits, so more bytes than sizeof(int_t)
  // may be needed to cover the full range of the type (e.g. uint64_t needs
  // up to 10 bytes, not 8)
  constexpr std::size_t max_bytes = (sizeof(int_t) * 8 + 6) / 7;
  for (std::size_t i = 0; i < max_bytes; ++i) {
    if (current_index + i >= end_index) {
      // the input ends inside the value
      current_index = end_index;
      complete = false;
      return ret;
    }
    ret |= (static_cast<int_t>(input[current_index + i] & 127)) << (7 * i);
    // If the next-byte flag is set
    if (!(input[current_index + i] & 128)) {
      current_index += i + 1;
      return ret;
    }
  }
  // no terminating byte within max_bytes: longer than int_t allows
  current_index += max_bytes;
  complete = false;
  return ret;
}

// ifstream version
template <typename int_t, typename Container>
int_t decode_varint_7(std::ifstream &input, std::size_t &current_index,
                      std::size_t end_index, bool &complete) {
  int_t ret = 0;
  // each byte only carries 7 payload bits, so more bytes than sizeof(int_t)
  // may be needed to cover the full range of the type (e.g. uint64_t needs
  // up to 10 bytes, not 8)
  constexpr std::size_t max_bytes = (sizeof(int_t) * 8 + 6) / 7;
  for (std::size_t i = 0; i < max_bytes; ++i) {

    // read byte from file stream
    char current_byte = 0;
    if (current_index + i >= end_index || !input.read(&current_byte, 1)) {
      // the input ends inside the value
      current_index = end_index;
      complete = false;
      return ret;
    }
    uint8_t byte = static_cast<uint8_t>(current_byte);

    ret |= (static_cast<int_t>(byte & 127)) << (7 * i);
    // If the next-byte flag is set
    if (!(byte & 128)) {
      current_index += i + 1;
      return ret;
    }
  }
  // no terminating byte within max_bytes: longer than int_t allows
  current_index += max_bytes;
  complete = false;
  return ret;
}

// Unsigned integer variable-length encoding functions
template <typename int_t, typename Container>
typename std::enable_if<std::is_integral_v<int_t> && !std::is_signed_v<int_t>,
                        void>::type
encode_varint(int_t value, Container &output, std::size_t &byte_index) {
  encode_varint_7<int_t>(value, output, byte_index);
}

template <typename int_t, typename Container>
typename std::enable_if<std::is_integral_v<int_t> && !std::is_signed_v<int_t>,
                        int_t>::type
decode_varint(Container &input, std::size_t &current_index,
              std::size_t end_index, bool &complete) {
  return decode_varint_7<int_t, Container>(input, current_index, end_index,
                                           complete);
}

// Signed integer variable-length encoding functions
template <typename int_t, typename Container>
typename std::enable_if<std::is_integral_v<int_t> && std::is_signed_v<int_t>,
                        void>::type
encode_varint(int_t value, Container &output, std::size_t &byte_index) {
  // first octet
  if (encode_varint_firstbyte_6<int_t>(value, output, byte_index)) {
    // rest of the octets
    encode_varint_7<int_t>(value, output, byte_index);
  }
}

template <typename int_t, typename Container>
typename std::enable_if<std::is_integral_v<int_t> && std::is_signed_v<int_t>,
                        int_t>::type
decode_varint(Container &input, std::size_t &current_index,
              std::size_t end_index, bool &complete) {
  // decode first byte
  bool is_negative = false, multibyte = false;
  auto ret = decode_varint_firstbyte_6<int_t, Container>(
      input, current_index, end_index, complete, is_negative, multibyte);

  // decode rest of the bytes
  // if continuation bit is set
  if (complete && multibyte) {
    ret |= decode_varint_7<int_t, Container>(input, current_index, end_index,
                                             complete);
  }

  if (is_negative) {
    ret *= -1;
  }

  return ret;
}

} // namespace detail

} // namespace alpaca
