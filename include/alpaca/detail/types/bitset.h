#pragma once
#ifndef ALPACA_EXCLUDE_SUPPORT_STD_BITSET
#include <alpaca/detail/to_bytes.h>
#include <alpaca/detail/type_info.h>
#include <system_error>
#include <vector>

namespace alpaca {

namespace detail {

template <typename T>
typename std::enable_if<is_bitset<T>::value, void>::type
type_info(
    std::vector<uint8_t> &typeids,
    std::unordered_map<std::string_view, std::size_t> &struct_visitor_map) {
  typeids.push_back(to_byte<field_type::bitset>());
  using value_type = typename T::value_type;
  type_info<value_type>(typeids, struct_visitor_map);
}

template <options O, std::size_t N, typename Container>
void to_bytes_router(const std::bitset<N> &input, Container &bytes, std::size_t &byte_index);

template <options O, std::size_t N, typename Container>
void to_bytes_from_bitset_type(const std::bitset<N> &input, Container &bytes,
                               std::size_t &byte_index) {
  // save bitset size
  to_bytes_router<O, size_t_serialized_type>((size_t_serialized_type) input.size(), bytes, byte_index);

  // serialize the bitset itself into (bits/8 + 1) bytes
  int num_bytes = input.size() / 8 + 1;
  for (int i=0; i < num_bytes; ++i) {
    uint8_t byte = 0;
    for (int bit = 0; bit < 8; ++bit) {
      int bit_index = i * 8 + bit;
      // bits 0 .. N - 1 only: input[N] is past the end of the bitset (the
      // padding bits of the last byte stay 0, as before)
      if (bit_index >= static_cast<int>(input.size())) break;
      if (input[bit_index]) byte |= (1 << bit);
    }
    to_bytes<O>(bytes, byte_index, byte);
  }
}

template <options O, typename Container, std::size_t N>
void to_bytes(Container &bytes, std::size_t &byte_index,
              const std::bitset<N> &input) {
  to_bytes_from_bitset_type<O>(input, bytes, byte_index);
}

template <options O, typename T, typename Container>
void from_bytes_router(T &output, Container &bytes, std::size_t &byte_index,
                       std::size_t &end_index, std::error_code &error_code);

template <options O, std::size_t N, typename Container>
bool from_bytes_to_bitset(std::bitset<N> &value, Container &bytes,
                          std::size_t &current_index, std::size_t &end_index,
                          std::error_code &error_code) {

  if (current_index >= end_index) {
    // end of input
    // return true for forward compatibility, unless strict mode is enabled
    if constexpr (detail::strict<O>()) {
      error_code = std::make_error_code(std::errc::bad_message);
      return false;
    } else {
      return true;
    }
  }

  // current byte is the size of the vector
  size_t_serialized_type size = 0;
  detail::from_bytes<O, size_t_serialized_type>(size, bytes, current_index, end_index,
                                     error_code);

  if (size != N) {
    // the bitset we received is not the same size as the bitset we were given
    error_code = std::make_error_code(std::errc::invalid_argument);

    // stop here
    return false;
  }

  // we encode the number of bits as the size, but when we actually serialize
  // them we pack them, so we need to only deserialize (size/8 + 1) bytes.
  std::size_t num_serialized_bytes = size / 8 + 1;

  if (num_serialized_bytes > bytes_remaining(current_index, end_index)) {
    // size is greater than the number of bytes remaining
    error_code = std::make_error_code(std::errc::value_too_large);

    // stop here
    return false;
  }

  // reset the value to 0
  value.reset();

  for (size_t_serialized_type i = 0; i < num_serialized_bytes; ++i) {
    uint8_t byte{};
    from_bytes_router<O>(byte, bytes, current_index, end_index, error_code);
    if (error_code) {
      // something went wrong
      return false;
    }
    // loop over the bits
    for (int j=0; j<8; ++j) {
      int bit_index = i * 8 + j;
      // bits 0 .. size - 1 only: value[size] is past the end of the bitset
      if (bit_index >= static_cast<int>(size)) break;
      bool bit = static_cast<bool>(byte & (1 << j));
      value[bit_index] = bit;
    }
  }

  return true;
}

template <options O, std::size_t N, typename Container>
bool from_bytes(std::bitset<N> &output, Container &bytes,
                std::size_t &byte_index, std::size_t &end_index,
                std::error_code &error_code) {
  return from_bytes_to_bitset<O>(output, bytes, byte_index, end_index,
                                 error_code);
}

} // namespace detail

} // namespace alpaca
#endif
