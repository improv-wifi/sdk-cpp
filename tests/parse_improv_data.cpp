// Bounds tests for parse_improv_data(). Build with AddressSanitizer so a read past the frame fails the run.
#include <cstdio>

#include "../src/improv.h"

using Bytes = std::vector<uint8_t>;

static int failures = 0;

static void expect(const char *name, bool checksum, bool passed) {
  if (passed)
    return;
  fprintf(stderr, "FAIL: %s (%s checksum)\n", name, checksum ? "with" : "without");
  failures++;
}

// length_error is added to the length byte; the checksum still matches the frame
static Bytes make_frame(improv::Command command, const Bytes &payload, bool checksum, int length_error = 0) {
  Bytes frame{command, static_cast<uint8_t>(payload.size() + length_error)};
  frame.insert(frame.end(), payload.begin(), payload.end());
  if (checksum) {
    uint8_t sum = 0;
    for (uint8_t byte : frame)
      sum += byte;
    frame.push_back(sum);
  }
  return Bytes(frame);  // a copy has no spare capacity, so the sanitizer sees the exact end
}

struct SettingsCase {
  const char *name;
  Bytes payload;
  bool valid;
  std::string ssid;
  std::string password;
};

static void test_wifi_settings() {
  const std::vector<SettingsCase> cases{
      {"normal", {2, 'a', 'b', 3, 'x', 'y', 'z'}, true, "ab", "xyz"},
      {"open network", {2, 'a', 'b', 0}, true, "ab", ""},
      {"empty SSID and password", {0, 0}, true, "", ""},
      {"password length one too long", {2, 'a', 'b', 4, 'x', 'y', 'z'}, false, "", ""},
      {"missing password length", {2, 'a', 'b'}, false, "", ""},
      {"SSID length one too long", {3, 'a', 'b'}, false, "", ""},
      {"SSID length 255", {255, 'a'}, false, "", ""},
      {"only the SSID length", {0}, false, "", ""},
      {"no payload", {}, false, "", ""},
  };
  for (const auto &test : cases) {
    for (bool checksum : {true, false}) {
      auto result = improv::parse_improv_data(make_frame(improv::WIFI_SETTINGS, test.payload, checksum), checksum);
      expect(test.name, checksum,
             result.command == (test.valid ? improv::WIFI_SETTINGS : improv::UNKNOWN) && result.ssid == test.ssid &&
                 result.password == test.password);
    }
  }
}

static void test_frame_lengths() {
  // The length byte allows up to 255 payload bytes, so a frame is up to 258 bytes with its checksum
  for (size_t size = 0; size <= 255; size++) {
    const std::string name = "payload of " + std::to_string(size) + " bytes";
    for (bool checksum : {true, false}) {
      auto frame = make_frame(improv::GET_DEVICE_INFO, Bytes(size, 'a'), checksum);
      expect(name.c_str(), checksum, improv::parse_improv_data(frame, checksum).command == improv::GET_DEVICE_INFO);
      if (checksum) {
        frame.back()++;
        expect("wrong checksum", checksum, improv::parse_improv_data(frame).command == improv::BAD_CHECKSUM);
      }
    }
  }
}

static void test_wrong_length_byte() {
  for (bool checksum : {true, false}) {
    for (int error : {-1, 1}) {
      auto frame = make_frame(improv::GET_DEVICE_INFO, {'a', 'b', 'c'}, checksum, error);
      expect(error < 0 ? "length byte too small" : "length byte too large", checksum,
             improv::parse_improv_data(frame, checksum).command == improv::UNKNOWN);
    }
  }
}

static void test_short_input() {
  for (bool checksum : {true, false}) {
    expect("0 bytes", checksum, improv::parse_improv_data(Bytes{}, checksum).command == improv::UNKNOWN);
    expect("1 byte", checksum,
           improv::parse_improv_data(Bytes{improv::GET_DEVICE_INFO}, checksum).command == improv::UNKNOWN);
  }
  expect("header without a checksum byte", true,
         improv::parse_improv_data(Bytes{improv::GET_DEVICE_INFO, 0}).command == improv::UNKNOWN);
}

int main() {
  test_wifi_settings();
  test_frame_lengths();
  test_wrong_length_byte();
  test_short_input();
  printf("%s\n", failures == 0 ? "All tests passed" : "Tests failed");
  return failures == 0 ? 0 : 1;
}
