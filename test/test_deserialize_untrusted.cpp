#include <alpaca/alpaca.h>
#include <bitset>
#include <climits>
#include <doctest.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
using namespace alpaca;

using doctest::test_suite;

// Deserializing input that is truncated, corrupt or hostile must fail cleanly:
// no read past the end of the buffer, no undefined behavior, no unbounded
// loops. Every buffer here is exactly sized, so an over-read is a sanitizer
// report (run the suite under -fsanitize=address,undefined to see one; the
// bitset case needs libc++ hardening, -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG).
//
// The option sets are at namespace scope: MSVC cannot use a function-local
// constexpr as a template argument inside doctest's REQUIRE lambda.
namespace {
constexpr auto FIXED = options::fixed_length_encoding;
constexpr auto FIXED_STRICT = options::fixed_length_encoding | options::strict;
constexpr auto VARINT = options::none;

struct untrusted_scalars {
  uint8_t tag;
  float f;
  uint32_t u;
  double d;
  uint64_t big;
};

struct untrusted_u32 {
  uint32_t value;
};

struct untrusted_i32 {
  int32_t value;
};

struct untrusted_i64 {
  int64_t value;
};

struct untrusted_float {
  float value;
};

struct untrusted_bool {
  bool value;
};

struct untrusted_map {
  uint8_t tag;
  std::map<uint8_t, float> values;
};

struct untrusted_names {
  uint8_t tag;
  std::vector<std::string> names;
};

struct untrusted_bits8 {
  std::bitset<8> bits;
};

struct untrusted_bits16 {
  std::bitset<16> bits;
};

template <options O, typename T>
std::error_code deserialize_error(const std::vector<uint8_t> &input) {
  std::vector<uint8_t> bytes(input); // exactly sized
  std::error_code ec;
  (void)deserialize<O, T>(bytes, bytes.size(), ec);
  return ec;
}
} // namespace

TEST_CASE("Deserialize untrusted - every truncation of fixed-length scalars "
          "fails without reading past the end" *
          test_suite("untrusted")) {
  std::vector<uint8_t> full;
  untrusted_scalars s{1, 2.5f, 0xdeadbeef, 3.25, 0x0102030405060708ull};
  serialize<FIXED>(s, full);
  REQUIRE(full.size() == 1 + 4 + 4 + 8 + 8);

  // a prefix that ends inside a value: before the fix, the check compared the
  // buffer's total size (not the bytes left) and read up to 7 bytes past it
  for (std::size_t n = 2; n < full.size(); ++n) {
    if (n == 1 || n == 5 || n == 9 || n == 17)
      continue; // ends exactly on a field boundary
    const std::vector<uint8_t> prefix(full.begin(), full.begin() + n);
    const auto ec = deserialize_error<FIXED, untrusted_scalars>(prefix);
    CAPTURE(n);
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }

  // the whole buffer still round-trips
  std::error_code ec;
  auto back = deserialize<FIXED, untrusted_scalars>(full, full.size(), ec);
  REQUIRE((bool)ec == false);
  REQUIRE(back.u == 0xdeadbeef);
  REQUIRE(back.big == 0x0102030405060708ull);
}

TEST_CASE("Deserialize untrusted - values at odd offsets are read correctly" *
          test_suite("untrusted")) {
  // the uint8_t tag puts every later field at an odd offset: the values must
  // come back intact (read with memcpy, never through a misaligned pointer)
  std::vector<uint8_t> bytes;
  untrusted_scalars s{7, -1.5f, 0x01020304, -2.75, 0xfffffffffffffffeull};
  serialize<FIXED>(s, bytes);
  std::error_code ec;
  auto back = deserialize<FIXED, untrusted_scalars>(bytes, bytes.size(), ec);
  REQUIRE((bool)ec == false);
  REQUIRE(back.tag == 7);
  REQUIRE(back.f == -1.5f);
  REQUIRE(back.u == 0x01020304);
  REQUIRE(back.d == -2.75);
  REQUIRE(back.big == 0xfffffffffffffffeull);
}

TEST_CASE("Deserialize untrusted - a varint cut short or too long is an error" *
          test_suite("untrusted")) {
  // continuation bit set on the last byte: the value never ends
  {
    const auto ec = deserialize_error<VARINT, untrusted_u32>({0x80});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }
  {
    const auto ec = deserialize_error<VARINT, untrusted_u32>({0xff, 0xff});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }
  // more continuation bytes than a uint32_t can need (5)
  {
    const auto ec = deserialize_error<VARINT, untrusted_u32>(
        {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::value_too_large));
  }
  // a valid varint still decodes
  {
    std::vector<uint8_t> bytes;
    serialize<VARINT>(untrusted_u32{300000}, bytes);
    std::error_code ec;
    auto back = deserialize<VARINT, untrusted_u32>(bytes, bytes.size(), ec);
    REQUIRE((bool)ec == false);
    REQUIRE(back.value == 300000);
  }
}

TEST_CASE("Deserialize untrusted - varints out of the type's range are an "
          "error, and the minimum values round-trip" *
          test_suite("untrusted")) {
  // a fifth byte carrying more than the 4 bits a uint32_t has left decoded
  // (silently truncated) to 0
  {
    const auto ec = deserialize_error<VARINT, untrusted_u32>(
        {0x80, 0x80, 0x80, 0x80, 0x10});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::value_too_large));
  }
  // the largest uint32_t is still fine
  {
    std::vector<uint8_t> bytes{0xff, 0xff, 0xff, 0xff, 0x0f};
    std::error_code ec;
    auto back = deserialize<VARINT, untrusted_u32>(bytes, bytes.size(), ec);
    REQUIRE((bool)ec == false);
    REQUIRE(back.value == 0xffffffffu);
  }
  // a negative magnitude of 2^32 - 1 does not fit an int32_t
  {
    const auto ec = deserialize_error<VARINT, untrusted_i32>(
        {0xff, 0xff, 0xff, 0xff, 0xff, 0x0f});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::value_too_large));
  }
  // the minimum values: their magnitude does not fit the signed type, so
  // negating it overflowed (they used to encode as one byte, 0x80, and come
  // back as 0)
  for (const int32_t v : {INT32_MIN, INT32_MIN + 1, INT32_MAX, -1, 0}) {
    std::vector<uint8_t> bytes;
    serialize<VARINT>(untrusted_i32{v}, bytes);
    std::error_code ec;
    auto back = deserialize<VARINT, untrusted_i32>(bytes, bytes.size(), ec);
    CAPTURE(v);
    REQUIRE((bool)ec == false);
    REQUIRE(back.value == v);
  }
  {
    std::vector<uint8_t> bytes;
    serialize<VARINT>(untrusted_i32{INT32_MIN}, bytes);
    REQUIRE(bytes == std::vector<uint8_t>{0xc0, 0x80, 0x80, 0x80, 0x80, 0x08});
  }
  for (const int64_t v : {INT64_MIN, INT64_MIN + 1, INT64_MAX}) {
    std::vector<uint8_t> bytes;
    serialize<VARINT>(untrusted_i64{v}, bytes);
    std::error_code ec;
    auto back = deserialize<VARINT, untrusted_i64>(bytes, bytes.size(), ec);
    CAPTURE(v);
    REQUIRE((bool)ec == false);
    REQUIRE(back.value == v);
  }
}

TEST_CASE("Deserialize untrusted - a file shorter than its declared size is an "
          "error" *
          test_suite("untrusted")) {
  // one byte on disk, four declared: the read must fail rather than use
  // bytes that were never read
  const char *path = "tmp_untrusted_short.bin";
  {
    std::ofstream os(path, std::ios::out | std::ios::binary);
    os.put(0x01);
  }
  {
    std::error_code ec;
    std::ifstream is(path, std::ios::in | std::ios::binary);
    (void)deserialize<FIXED, untrusted_float>(is, 4, ec);
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }
  {
    // a varint cut short by the end of the file
    std::ofstream os(path, std::ios::out | std::ios::binary);
    os.put(char(0x80)); // continuation bit set, nothing after it
  }
  {
    std::error_code ec;
    std::ifstream is(path, std::ios::in | std::ios::binary);
    (void)deserialize<VARINT, untrusted_u32>(is, 4, ec);
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }
  std::filesystem::remove(path);
}

TEST_CASE("Deserialize untrusted - any nonzero byte reads as true" *
          test_suite("untrusted")) {
  // loading a byte other than 0 or 1 directly into a bool is undefined
  // behavior; it reads as true
  for (const uint8_t byte : {uint8_t{0}, uint8_t{1}, uint8_t{2}, uint8_t{0x80},
                             uint8_t{0xff}}) {
    std::vector<uint8_t> bytes{byte};
    std::error_code ec;
    auto back = deserialize<FIXED, untrusted_bool>(bytes, bytes.size(), ec);
    CAPTURE(int(byte));
    REQUIRE((bool)ec == false);
    REQUIRE(back.value == (byte != 0));
  }
}

TEST_CASE("Deserialize untrusted - a truncated container size cannot wrap the "
          "bounds check" *
          test_suite("untrusted")) {
  // the map's 4-byte size is cut after 2 bytes. Before the fix the size read
  // went past the end, the size check `size > end_index - current_index`
  // wrapped around, and the map loop ran ~4 billion times.
  {
    const auto ec =
        deserialize_error<FIXED_STRICT, untrusted_map>({0x01, 0xff, 0xff});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }
  {
    const auto ec = deserialize_error<FIXED, untrusted_names>({0x01, 0x10});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
  }
  // a size larger than the bytes left is still value_too_large
  {
    const auto ec = deserialize_error<FIXED, untrusted_map>(
        {0x01, 0xff, 0xff, 0xff, 0x7f, 0x00, 0x00});
    REQUIRE((bool)ec == true);
    REQUIRE(ec.value() == static_cast<int>(std::errc::value_too_large));
  }
}

TEST_CASE("Deserialize untrusted - an element error stops a map" *
          test_suite("untrusted")) {
  // two entries announced, the second one's float is cut short: the loop
  // must stop on the error rather than keep reading
  std::vector<uint8_t> bytes;
  untrusted_map m{1, {{1, 1.5f}, {2, 2.5f}}};
  serialize<FIXED>(m, bytes);
  bytes.resize(bytes.size() - 2);
  const auto ec = deserialize_error<FIXED, untrusted_map>(bytes);
  REQUIRE((bool)ec == true);
  REQUIRE(ec.value() == static_cast<int>(std::errc::message_size));
}

TEST_CASE("Deserialize untrusted - bitsets keep to their own bits" *
          test_suite("untrusted")) {
  // the packed bytes carry (size / 8 + 1) bytes, i.e. more bits than the
  // bitset holds: only bits 0 .. N - 1 may be written
  {
    std::vector<uint8_t> bytes;
    serialize<FIXED>(untrusted_bits8{std::bitset<8>{0xff}}, bytes);
    std::error_code ec;
    auto back = deserialize<FIXED, untrusted_bits8>(bytes, bytes.size(), ec);
    REQUIRE((bool)ec == false);
    REQUIRE(back.bits.to_ulong() == 0xff);
  }
  {
    std::vector<uint8_t> bytes;
    serialize<FIXED>(untrusted_bits16{std::bitset<16>{0xa5c3}}, bytes);
    std::error_code ec;
    auto back = deserialize<FIXED, untrusted_bits16>(bytes, bytes.size(), ec);
    REQUIRE((bool)ec == false);
    REQUIRE(back.bits.to_ulong() == 0xa5c3);
  }
}
