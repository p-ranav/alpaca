#pragma once
#include <alpaca/detail/output_container.h>
#include <cstdint>
#include <limits>
#include <type_traits>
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

// The outcome of decoding one varint.
enum class varint_status {
  ok,           ///< decoded
  truncated,    ///< the input ends inside the value
  out_of_range, ///< more bits than the type holds, or no terminating byte
};

// Signed values: the first octet holds the sign (bit 7), a "more bytes" flag
// (bit 6) and the low 6 bits of the magnitude; when the flag is set the whole
// magnitude follows as an unsigned 7-bit varint. The magnitude is computed in
// the unsigned type, so the minimum value (whose magnitude does not fit the
// signed type) encodes and decodes like any other.
template <typename int_t, typename Container>
bool encode_varint_firstbyte_6(int_t value,
                               std::make_unsigned_t<int_t> &magnitude,
                               Container &output, std::size_t &byte_index) {
  using uint_t = std::make_unsigned_t<int_t>;
  uint8_t octet = 0;
  if (value < 0) {
    magnitude = uint_t(0) - static_cast<uint_t>(value);
    SET_BIT(octet, 7);
  } else {
    magnitude = static_cast<uint_t>(value);
  }
  if (magnitude > 63) {
    // Set the next byte flag
    octet |= ((uint8_t)(magnitude & 63)) | 64;
    append(octet, output, byte_index);
    return true; // multibyte
  } else {
    octet |= ((uint8_t)(magnitude & 63));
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

template <typename uint_t, typename Container>
typename std::enable_if<!std::is_same_v<Container, std::ifstream>, uint_t>::type
decode_varint_firstbyte_6(Container &input, std::size_t &current_index,
                          std::size_t end_index, varint_status &status,
                          bool &negative, bool &multibyte) {
  if (current_index >= end_index) {
    status = varint_status::truncated;
    return 0;
  }
  const uint8_t byte = static_cast<uint8_t>(input[current_index++]);
  negative = byte & 128;
  multibyte = byte & 64;
  return static_cast<uint_t>(byte & 63);
}

template <typename uint_t, typename Container>
typename std::enable_if<std::is_same_v<Container, std::ifstream>, uint_t>::type
decode_varint_firstbyte_6(Container &input, std::size_t &current_index,
                          std::size_t end_index, varint_status &status,
                          bool &negative, bool &multibyte) {
  // read byte from file stream
  char current_byte = 0;
  if (current_index >= end_index || !input.read(&current_byte, 1)) {
    status = varint_status::truncated;
    return 0;
  }
  current_index += 1;
  const uint8_t byte = static_cast<uint8_t>(current_byte);
  negative = byte & 128;
  multibyte = byte & 64;
  return static_cast<uint_t>(byte & 63);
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

template <typename uint_t, typename Container>
void encode_varint_7(uint_t value, Container &output, std::size_t &byte_index) {
  static_assert(std::is_unsigned_v<uint_t>, "encode the magnitude, unsigned");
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

// Fold one 7-bit group into an unsigned accumulator, refusing bits beyond its
// width (e.g. a fifth byte of a uint32_t may only carry 4 bits).
template <typename uint_t>
bool varint_7_accumulate(uint_t &ret, uint8_t byte, std::size_t i) {
  constexpr std::size_t width = sizeof(uint_t) * 8;
  const std::size_t shift = 7 * i;
  const uint_t payload = static_cast<uint_t>(byte & 127);
  if (shift + 7 > width && (payload >> (width - shift)) != 0) {
    return false;
  }
  ret |= payload << shift;
  return true;
}

template <typename uint_t, typename Container>
typename std::enable_if<!std::is_same_v<Container, std::ifstream>, uint_t>::type
decode_varint_7(Container &input, std::size_t &current_index,
                std::size_t end_index, varint_status &status) {
  static_assert(std::is_unsigned_v<uint_t>, "decode the magnitude, unsigned");
  uint_t ret = 0;
  // each byte only carries 7 payload bits, so more bytes than sizeof(uint_t)
  // may be needed to cover the full range of the type (e.g. uint64_t needs
  // up to 10 bytes, not 8)
  constexpr std::size_t max_bytes = (sizeof(uint_t) * 8 + 6) / 7;
  for (std::size_t i = 0; i < max_bytes; ++i) {
    if (current_index + i >= end_index) {
      // the input ends inside the value
      current_index = end_index;
      status = varint_status::truncated;
      return ret;
    }
    const uint8_t byte = static_cast<uint8_t>(input[current_index + i]);
    if (!varint_7_accumulate(ret, byte, i)) {
      current_index += i + 1;
      status = varint_status::out_of_range;
      return ret;
    }
    // If the next-byte flag is set
    if (!(byte & 128)) {
      current_index += i + 1;
      return ret;
    }
  }
  // no terminating byte within max_bytes: longer than uint_t allows
  current_index += max_bytes;
  status = varint_status::out_of_range;
  return ret;
}

// ifstream version
template <typename uint_t, typename Container>
typename std::enable_if<std::is_same_v<Container, std::ifstream>, uint_t>::type
decode_varint_7(Container &input, std::size_t &current_index,
                std::size_t end_index, varint_status &status) {
  static_assert(std::is_unsigned_v<uint_t>, "decode the magnitude, unsigned");
  uint_t ret = 0;
  constexpr std::size_t max_bytes = (sizeof(uint_t) * 8 + 6) / 7;
  for (std::size_t i = 0; i < max_bytes; ++i) {
    // read byte from file stream
    char current_byte = 0;
    if (current_index + i >= end_index || !input.read(&current_byte, 1)) {
      // the input ends inside the value
      current_index = end_index;
      status = varint_status::truncated;
      return ret;
    }
    const uint8_t byte = static_cast<uint8_t>(current_byte);
    if (!varint_7_accumulate(ret, byte, i)) {
      current_index += i + 1;
      status = varint_status::out_of_range;
      return ret;
    }
    // If the next-byte flag is set
    if (!(byte & 128)) {
      current_index += i + 1;
      return ret;
    }
  }
  // no terminating byte within max_bytes: longer than uint_t allows
  current_index += max_bytes;
  status = varint_status::out_of_range;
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
              std::size_t end_index, varint_status &status) {
  return decode_varint_7<int_t, Container>(input, current_index, end_index,
                                           status);
}

// Signed integer variable-length encoding functions
template <typename int_t, typename Container>
typename std::enable_if<std::is_integral_v<int_t> && std::is_signed_v<int_t>,
                        void>::type
encode_varint(int_t value, Container &output, std::size_t &byte_index) {
  std::make_unsigned_t<int_t> magnitude = 0;
  // first octet
  if (encode_varint_firstbyte_6<int_t>(value, magnitude, output, byte_index)) {
    // rest of the octets: the whole magnitude
    encode_varint_7(magnitude, output, byte_index);
  }
}

template <typename int_t, typename Container>
typename std::enable_if<std::is_integral_v<int_t> && std::is_signed_v<int_t>,
                        int_t>::type
decode_varint(Container &input, std::size_t &current_index,
              std::size_t end_index, varint_status &status) {
  using uint_t = std::make_unsigned_t<int_t>;
  // decode first byte
  bool is_negative = false, multibyte = false;
  uint_t magnitude = decode_varint_firstbyte_6<uint_t, Container>(
      input, current_index, end_index, status, is_negative, multibyte);

  // decode rest of the bytes
  // if continuation bit is set
  if (status == varint_status::ok && multibyte) {
    magnitude |= decode_varint_7<uint_t, Container>(input, current_index,
                                                    end_index, status);
  }
  if (status != varint_status::ok) {
    return 0;
  }

  // the largest magnitude each sign can hold: max for positive values,
  // max + 1 for negative ones (the minimum value)
  constexpr uint_t max_positive =
      static_cast<uint_t>(std::numeric_limits<int_t>::max());
  if (magnitude > max_positive + (is_negative ? 1 : 0)) {
    status = varint_status::out_of_range;
    return 0;
  }
  if (!is_negative) {
    return static_cast<int_t>(magnitude);
  }
  if (magnitude == max_positive + 1) {
    return std::numeric_limits<int_t>::min();
  }
  return -static_cast<int_t>(magnitude);
}

} // namespace detail

} // namespace alpaca
