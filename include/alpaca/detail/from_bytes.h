#pragma once
#include <alpaca/detail/endian.h>
#include <alpaca/detail/options.h>
#include <alpaca/detail/variable_length_encoding.h>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <system_error>
#include <vector>

namespace alpaca {

namespace detail {

// Copy a value out of the byte buffer. Always a memcpy: dereferencing a
// reinterpret_cast pointer into the buffer is undefined behavior whenever the
// address is misaligned for T, and reads uint8_t storage through a T glvalue
// (a strict-aliasing violation) even when it is aligned. Compilers turn a
// fixed-size memcpy into a single load where the target allows unaligned
// access, so this costs nothing; force_aligned_access is therefore always on.
template <options O, typename T>
void get_aligned(T& value, const uint8_t* bytes, size_t current_index)
{
  if constexpr (std::is_same_v<T, bool>) {
    // only 0 and 1 are valid bool object representations: any other byte
    // value read as a bool is undefined behavior
    uint8_t byte = 0;
    std::memcpy(&byte, bytes + current_index, 1);
    value = byte != 0;
  } else {
    std::memcpy(&value, bytes + current_index, sizeof(T));
  }
}

// The number of bytes left between current_index and end_index: 0 (rather
// than a wrapped-around huge value) once current_index is at or past the end.
inline std::size_t bytes_remaining(std::size_t current_index,
                                   std::size_t end_index) {
  return current_index < end_index ? end_index - current_index : 0;
}


template <options O, typename Container>
typename std::enable_if<!std::is_array_v<Container>, bool>::type
from_bytes_crc32(uint32_t &value, Container &bytes, std::size_t &current_index,
                 std::size_t &end_index, std::error_code &) {
  constexpr auto num_bytes_to_read = 4;

  if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
    return false;
  }

  get_aligned<O>(value, &bytes[0], current_index);

  update_value_based_on_alpaca_endian_rules<O, uint32_t>(value);
  current_index += num_bytes_to_read;
  return true;
}

template <options O, typename Container>
typename std::enable_if<std::is_array_v<Container>, bool>::type
from_bytes_crc32(uint32_t &value, Container &bytes, std::size_t &current_index,
                 std::size_t &end_index, std::error_code &) {
  constexpr auto num_bytes_to_read = 4;

  if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
    return false;
  }

  get_aligned<O>(value, &bytes[0], current_index);

  update_value_based_on_alpaca_endian_rules<O, uint32_t>(value);
  current_index += num_bytes_to_read;
  return true;
}

// char, bool, small ints, float, double
// read as is
template <options O, typename T, typename Container>
typename std::enable_if<
    !std::is_same_v<Container, std::ifstream> && !std::is_array_v<Container> &&
        (std::is_same_v<T, int8_t> || std::is_same_v<T, int16_t> ||
         std::is_same_v<T, uint8_t> || std::is_same_v<T, uint16_t> ||
         std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
         std::is_same_v<T, char16_t> || std::is_same_v<T, char32_t> ||
         std::is_same_v<T, bool> || std::is_same_v<T, float> ||
         std::is_same_v<T, double>),
    bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  if constexpr (std::is_same_v<T, uint8_t> || std::is_same_v<T, int8_t>) {
    // there should be at least 1 byte
    if (end_index - current_index < 1) {
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
  } else if constexpr (std::is_same_v<T, uint16_t> ||
                       std::is_same_v<T, int16_t>) {
    // there should be at least 2 bytes
    if (end_index - current_index < 2) {
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
  }

  constexpr auto num_bytes_to_read = sizeof(T);
  if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
    // not enough bytes left for the value
    error_code = std::make_error_code(std::errc::message_size);
    return false;
  }

  get_aligned<O>(value, &bytes[0], current_index);
  current_index += num_bytes_to_read;
  update_value_based_on_alpaca_endian_rules<O, T>(value);
  return true;
}

// char, bool, small ints, float, double
// read as is
// c-style array version
template <options O, typename T, typename Container>
typename std::enable_if<
    std::is_array_v<Container> &&
        (std::is_same_v<T, int8_t> || std::is_same_v<T, int16_t> ||
         std::is_same_v<T, uint8_t> || std::is_same_v<T, uint16_t> ||
         std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
         std::is_same_v<T, char16_t> || std::is_same_v<T, char32_t> ||
         std::is_same_v<T, bool> || std::is_same_v<T, float> ||
         std::is_same_v<T, double>),
    bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  if constexpr (std::is_same_v<T, uint8_t> || std::is_same_v<T, int8_t>) {
    // there should be at least 1 byte
    if (end_index - current_index < 1) {
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
  } else if constexpr (std::is_same_v<T, uint16_t> ||
                       std::is_same_v<T, int16_t>) {
    // there should be at least 2 bytes
    if (end_index - current_index < 2) {
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
  }

  constexpr auto num_bytes_to_read = sizeof(T);
  if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
    // not enough bytes left for the value
    error_code = std::make_error_code(std::errc::message_size);
    return false;
  }

  get_aligned<O>(value, &bytes[0], current_index);
  current_index += num_bytes_to_read;
  update_value_based_on_alpaca_endian_rules<O, T>(value);
  return true;
}

// char, bool, small ints, float, double
// read as is
// ifstream version
template <options O, typename T, typename Container>
typename std::enable_if<
    std::is_same_v<Container, std::ifstream> &&
        (std::is_same_v<T, int8_t> || std::is_same_v<T, int16_t> ||
         std::is_same_v<T, uint8_t> || std::is_same_v<T, uint16_t> ||
         std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
         std::is_same_v<T, char16_t> || std::is_same_v<T, char32_t> ||
         std::is_same_v<T, bool> || std::is_same_v<T, float> ||
         std::is_same_v<T, double>),
    bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  if constexpr (std::is_same_v<T, uint8_t> || std::is_same_v<T, int8_t>) {
    // there should be at least 1 byte
    if (end_index - current_index < 1) {
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
  } else if constexpr (std::is_same_v<T, uint16_t> ||
                       std::is_same_v<T, int16_t>) {
    // there should be at least 2 bytes
    if (end_index - current_index < 2) {
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
  }

  constexpr auto num_bytes_to_read = sizeof(T);
  if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
    // not enough bytes left for the value
    error_code = std::make_error_code(std::errc::message_size);
    return false;
  }
  char value_bytes[num_bytes_to_read];
  if (!bytes.read(&value_bytes[0], num_bytes_to_read)) {
    // the file is shorter than the size it was declared to have
    error_code = std::make_error_code(std::errc::message_size);
    return false;
  }
  current_index += num_bytes_to_read;
  get_aligned<O>(value, (uint8_t*) &value_bytes[0], 0);

  update_value_based_on_alpaca_endian_rules<O, T>(value);
  return true;
}

// large ints
// decode variable-length encoding
template <options O, typename T, typename Container>
typename std::enable_if<
    !std::is_same_v<Container, std::ifstream> && !std::is_array_v<Container> &&
        (std::is_same_v<T, int32_t> || std::is_same_v<T, int64_t> ||
         std::is_same_v<T, uint32_t> || std::is_same_v<T, uint64_t> ||
         std::is_same_v<T, unsigned long> || std::is_same_v<T, long> ||
         std::is_same_v<T, unsigned long long> || std::is_same_v<T, long long> ||
         std::is_same_v<T, std::size_t>),
    bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  constexpr auto use_fixed_length_encoding = (
      // Do not perform VLQ if:
      // 1. if the system is little-endian and the requested byte order is
      // big-endian
      // 2. if the system is big-endian and the requested byte order is
      // little-endian
      // 3. If fixed length encoding is requested
      (is_system_little_endian() && detail::big_endian<O>()) ||
      (detail::fixed_length_encoding<O>()));

  if constexpr (use_fixed_length_encoding) {
    constexpr auto num_bytes_to_read = sizeof(T);
    if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
      // not enough bytes left for the value
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    get_aligned<O>(value, &bytes[0], current_index);
    current_index += num_bytes_to_read;
  } else {
    varint_status status = varint_status::ok;
    value = decode_varint<T>(bytes, current_index, end_index, status);
    if (status == varint_status::truncated) {
      // the input ends inside the value
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    if (status == varint_status::out_of_range) {
      // more bits than T holds
      error_code = std::make_error_code(std::errc::value_too_large);
      return false;
    }
  }

  update_value_based_on_alpaca_endian_rules<O, T>(value);
  return true;
}

// large ints
// decode variable-length encoding
// c-style array version
template <options O, typename T, typename Container>
typename std::enable_if<
    std::is_array_v<Container> &&
        (std::is_same_v<T, int32_t> || std::is_same_v<T, int64_t> ||
         std::is_same_v<T, uint32_t> || std::is_same_v<T, uint64_t> ||
         std::is_same_v<T, unsigned long> || std::is_same_v<T, long> ||
         std::is_same_v<T, unsigned long long> || std::is_same_v<T, long long> ||
         std::is_same_v<T, std::size_t>),
    bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  constexpr auto use_fixed_length_encoding = (
      // Do not perform VLQ if:
      // 1. if the system is little-endian and the requested byte order is
      // big-endian
      // 2. if the system is big-endian and the requested byte order is
      // little-endian
      // 3. If fixed length encoding is requested
      (is_system_little_endian() && detail::big_endian<O>()) ||
      (detail::fixed_length_encoding<O>()));

  if constexpr (use_fixed_length_encoding) {
    constexpr auto num_bytes_to_read = sizeof(T);
    if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
      // not enough bytes left for the value
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    get_aligned<O>(value, &bytes[0], current_index);
    current_index += num_bytes_to_read;
  } else {
    varint_status status = varint_status::ok;
    value = decode_varint<T>(bytes, current_index, end_index, status);
    if (status == varint_status::truncated) {
      // the input ends inside the value
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    if (status == varint_status::out_of_range) {
      // more bits than T holds
      error_code = std::make_error_code(std::errc::value_too_large);
      return false;
    }
  }

  update_value_based_on_alpaca_endian_rules<O, T>(value);
  return true;
}

// large ints
// decode variable-length encoding
// ifstream version
template <options O, typename T, typename Container>
typename std::enable_if<
    std::is_same_v<Container, std::ifstream> &&
        (std::is_same_v<T, int32_t> || std::is_same_v<T, int64_t> ||
         std::is_same_v<T, uint32_t> || std::is_same_v<T, uint64_t> ||
         std::is_same_v<T, unsigned long> || std::is_same_v<T, long> ||
         std::is_same_v<T, unsigned long long> || std::is_same_v<T, long long> ||
         std::is_same_v<T, std::size_t>),
    bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  constexpr auto use_fixed_length_encoding = (
      // Do not perform VLQ if:
      // 1. if the system is little-endian and the requested byte order is
      // big-endian
      // 2. if the system is big-endian and the requested byte order is
      // little-endian
      // 3. If fixed length encoding is requested
      (is_system_little_endian() && detail::big_endian<O>()) ||
      (detail::fixed_length_encoding<O>()));

  if constexpr (use_fixed_length_encoding) {
    constexpr auto num_bytes_to_read = sizeof(T);
    if (bytes_remaining(current_index, end_index) < num_bytes_to_read) {
      // not enough bytes left for the value
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    char value_bytes[num_bytes_to_read];
    if (!bytes.read(&value_bytes[0], num_bytes_to_read)) {
      // the file is shorter than the size it was declared to have
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    current_index += num_bytes_to_read;
    get_aligned<O>(value, (uint8_t*) &value_bytes[0], 0);
  } else {
    varint_status status = varint_status::ok;
    value = decode_varint<T>(bytes, current_index, end_index, status);
    if (status == varint_status::truncated) {
      // the input ends inside the value
      error_code = std::make_error_code(std::errc::message_size);
      return false;
    }
    if (status == varint_status::out_of_range) {
      // more bits than T holds
      error_code = std::make_error_code(std::errc::value_too_large);
      return false;
    }
  }

  update_value_based_on_alpaca_endian_rules<O, T>(value);
  return true;
}

// enum class
template <options O, typename T, typename Container>
typename std::enable_if<std::is_enum_v<T>, bool>::type
from_bytes(T &value, Container &bytes, std::size_t &current_index,
           std::size_t &end_index, std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input

    // default initialize the value
    value = T();

    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  using underlying_type = typename std::underlying_type<T>::type;
  underlying_type underlying_value{};
  from_bytes<O, underlying_type, Container>(
      underlying_value, bytes, current_index, end_index, error_code);
  value = static_cast<T>(underlying_value);
  return true;
}

} // namespace detail

} // namespace alpaca
