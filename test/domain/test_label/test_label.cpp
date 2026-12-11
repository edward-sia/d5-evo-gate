#include <string.h>
#include <unity.h>

#include "domain/label.h"

using namespace gate_access;

namespace {

const char kAccentAndEmoji[] = "Zo\xc3\xab \xf0\x9f\x9a\xb6";
const char kJoinedEmoji[] = "\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb";
const char kC1Control[] = "Al\xc2\x85ice";
const char kRightToLeftOverride[] = "Al\xe2\x80\xaeice";
const char kLeftToRightIsolate[] = "Al\xe2\x81\xa6ice";
const char kArabicLetterMark[] = "Al\xd8\x9cice";
const char kOverlong[] = "\xc0\xaf";
const char kSurrogate[] = "\xed\xa0\x80";
const char kTruncated[] = "\xe2\x82";
const char kAboveUnicode[] = "\xf4\x90\x80\x80";

bool valid(const char* text) { return isValidLabel(text, kMaxLabelBytes, true); }

}  // namespace

void setUp() {}

void tearDown() {}

void test_accepts_plain_and_unicode_text() {
  TEST_ASSERT_TRUE(valid("Alice"));
  TEST_ASSERT_TRUE(valid(kAccentAndEmoji));
  TEST_ASSERT_TRUE(valid(kJoinedEmoji));
}

void test_empty_text_is_valid_only_when_optional() {
  TEST_ASSERT_TRUE(isValidLabel("", kMaxUnitBytes, false));
  TEST_ASSERT_FALSE(isValidLabel("", kMaxLabelBytes, true));
  TEST_ASSERT_FALSE(isValidLabel(nullptr, kMaxLabelBytes, false));
}

void test_rejects_leading_and_trailing_spaces() {
  TEST_ASSERT_FALSE(valid(" Alice"));
  TEST_ASSERT_FALSE(valid("Alice "));
}

void test_rejects_control_and_bidi_characters() {
  TEST_ASSERT_FALSE(valid("Al\tice"));
  TEST_ASSERT_FALSE(valid(kC1Control));
  TEST_ASSERT_FALSE(valid(kRightToLeftOverride));
  TEST_ASSERT_FALSE(valid(kLeftToRightIsolate));
  TEST_ASSERT_FALSE(valid(kArabicLetterMark));
}

void test_rejects_malformed_utf8() {
  TEST_ASSERT_FALSE(valid(kOverlong));
  TEST_ASSERT_FALSE(valid(kSurrogate));
  TEST_ASSERT_FALSE(valid(kTruncated));
  TEST_ASSERT_FALSE(valid(kAboveUnicode));
}

void test_length_is_counted_in_bytes() {
  char text[kMaxLabelBytes + 2];
  memset(text, 'a', sizeof(text));
  text[kMaxLabelBytes] = 0;
  TEST_ASSERT_TRUE(valid(text));
  text[kMaxLabelBytes] = 'a';
  text[kMaxLabelBytes + 1] = 0;
  TEST_ASSERT_FALSE(valid(text));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_accepts_plain_and_unicode_text);
  RUN_TEST(test_empty_text_is_valid_only_when_optional);
  RUN_TEST(test_rejects_leading_and_trailing_spaces);
  RUN_TEST(test_rejects_control_and_bidi_characters);
  RUN_TEST(test_rejects_malformed_utf8);
  RUN_TEST(test_length_is_counted_in_bytes);
  return UNITY_END();
}
