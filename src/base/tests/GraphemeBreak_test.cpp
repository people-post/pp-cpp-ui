#include <ui/base/StringUtilities.h>
#include <ui/base/Types.h>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <sstream>
#include <doctest.h>

using namespace ui;

namespace {

// The cluster boundaries of `text`, as byte offsets (both ends included), three ways: every code point boundary asked
// alone, forward one cluster at a time, and backward one cluster at a time.
struct Boundaries {
  std::vector<size_t> asked;
  std::vector<size_t> forward;
  std::vector<size_t> backward;
};

Boundaries BoundariesOf(const String& text) {
  Boundaries out;
  const char* begin = text.data();
  const char* end = begin + text.size();
  for (const char* p = begin; p <= end; p = (p == end) ? end + 1 : StringUtilities::SeekForwardUTF8(p + 1, end))
    if (StringUtilities::IsGraphemeClusterBoundary(begin, p, end))
      out.asked.push_back(size_t(p - begin));
  out.forward.push_back(0);
  for (const char* p = begin; p < end;) {
    p = StringUtilities::SeekForwardGraphemeCluster(p, end);
    out.forward.push_back(size_t(p - begin));
  }
  out.backward.push_back(text.size());
  for (const char* p = end; p > begin;) {
    p = StringUtilities::SeekBackwardGraphemeCluster(p, begin);
    out.backward.insert(out.backward.begin(), size_t(p - begin));
  }
  return out;
}

std::vector<size_t> ClustersOf(const String& text) {
  const Boundaries b = BoundariesOf(text);
  CHECK(b.forward == b.asked);
  CHECK(b.backward == b.asked);
  return b.asked;
}

} // namespace

TEST_SUITE_BEGIN("GraphemeBreak");

// Every line of the Unicode Character Database's GraphemeBreakTest.txt: "÷ 0020 × 0308 ÷  # comment", ÷ a boundary,
// × none.
TEST_CASE("the Unicode conformance test passes") {
  std::ifstream file(UI_UNICODE_DATA_DIR "/GraphemeBreakTest.txt", std::ios::binary);
  REQUIRE(file.good());
  int cases = 0;
  std::string line;
  while (std::getline(file, line)) {
    line = line.substr(0, line.find('#'));
    std::istringstream fields(line);
    String text;
    std::vector<size_t> expected;
    std::string field;
    while (fields >> field) {
      if (field == "\xc3\xb7") // ÷
        expected.push_back(text.size());
      else if (field != "\xc3\x97") // ×
        text += StringUtilities::ToUTF8(static_cast<Character>(std::strtoul(field.c_str(), nullptr, 16)));
    }
    if (text.empty())
      continue;
    ++cases;
    const Boundaries b = BoundariesOf(text);
    INFO(line);
    CHECK(b.asked == expected);
    CHECK(b.forward == expected);
    CHECK(b.backward == expected);
  }
  CHECK(cases > 700);
}

TEST_CASE("regional indicators pair up from the start of the run") {
  const String flag_cn = "\xf0\x9f\x87\xa8\xf0\x9f\x87\xb3";
  const String flag_jp = "\xf0\x9f\x87\xaf\xf0\x9f\x87\xb5";
  const String lone_r = "\xf0\x9f\x87\xb7";
  CHECK(ClustersOf(flag_cn + flag_jp + flag_cn) == std::vector<size_t>{0, 8, 16, 24});
  CHECK(ClustersOf(flag_cn + flag_jp + lone_r) == std::vector<size_t>{0, 8, 16, 20});
  // Backward from the end of an even run does not pair the middle two.
  const String text = "a" + flag_cn + flag_jp;
  CHECK(StringUtilities::SeekBackwardGraphemeCluster(text.data() + text.size(), text.data()) == text.data() + 9);
  CHECK_FALSE(StringUtilities::IsGraphemeClusterBoundary(text.data(), text.data() + 13, text.data() + text.size()));
}

TEST_CASE("an emoji ZWJ sequence with skin tones and a keycap are one cluster each") {
  // Woman, medium skin tone, ZWJ, laptop; then 1, VS16, combining keycap.
  const String technologist = "\xf0\x9f\x91\xa9\xf0\x9f\x8f\xbd\xe2\x80\x8d\xf0\x9f\x92\xbb";
  const String keycap = "1\xef\xb8\x8f\xe2\x83\xa3";
  CHECK(ClustersOf(technologist + keycap) == std::vector<size_t>{0, 15, 22});
  // A ZWJ after a letter joins the letter, not the emoji after it.
  CHECK(ClustersOf("a\xe2\x80\x8d\xf0\x9f\x92\xbb") == std::vector<size_t>{0, 4, 8});
}

TEST_CASE("Indic conjuncts, Thai and Hangul marks stay with their letters") {
  // Devanagari KA VIRAMA SSA I-sign: one conjunct cluster.
  CHECK(ClustersOf("\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7\xe0\xa4\xbf") == std::vector<size_t>{0, 12});
  // Thai KO KAI with MAI EK, then SARA AM (a spacing mark).
  CHECK(ClustersOf("\xe0\xb8\x81\xe0\xb9\x88\xe0\xb8\xb3") == std::vector<size_t>{0, 9});
  // Hangul jamo L V T, then a precomposed LV syllable with a trailing T.
  CHECK(ClustersOf("\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8\xea\xb0\x80\xe1\x86\xa8") == std::vector<size_t>{0, 9, 15});
}

TEST_CASE("CR LF is one cluster and controls stand alone") {
  CHECK(ClustersOf("a\r\nb") == std::vector<size_t>{0, 1, 3, 4});
  CHECK(ClustersOf("\n\xcc\x81") == std::vector<size_t>{0, 1, 3});
  CHECK(ClustersOf("\r\r\n") == std::vector<size_t>{0, 1, 3});
}

TEST_CASE("broken UTF-8 is read a byte at a time without reading outside the text") {
  // Each byte that starts no whole sequence is its own cluster, forward and backward alike.
  const auto clusters = [](const String& text) {
    const Boundaries b = BoundariesOf(text);
    CHECK(b.backward == b.forward);
    return b.forward;
  };
  // A stray continuation byte first, a truncated sequence last.
  CHECK(clusters("\x80"
                 "a\xcc\x81\xf0\x9f") == std::vector<size_t>{0, 1, 4, 5, 6});
  // An overlong encoding is not read as the letter it spells.
  CHECK(clusters("\xc1\xa1") == std::vector<size_t>{0, 1, 2});
  CHECK(clusters("\xe0\xa4"
                 "a") == std::vector<size_t>{0, 1, 2, 3});
}

TEST_CASE("backspace takes marks one at a time, emoji and CR LF whole") {
  const auto backspace = [](const String& text) {
    return size_t(StringUtilities::SeekBackwardForBackspace(text.data() + text.size(), text.data()) - text.data());
  };
  CHECK(backspace("") == 0);
  CHECK(backspace("ab") == 1);
  CHECK(backspace("e\xcc\x81") == 1);                                        // the accent
  CHECK(backspace("\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7\xe0\xa4\xbf") == 9); // the vowel sign
  CHECK(backspace("\xe0\xb8\x81\xe0\xb9\x88") == 3);                         // the Thai tone mark
  CHECK(backspace("a\r\n") == 1);
  CHECK(backspace("\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd") == 0); // thumbs up, skin tone
  CHECK(backspace("\xf0\x9f\x87\xa8\xf0\x9f\x87\xb3") == 0); // a flag
  CHECK(backspace("x1\xef\xb8\x8f\xe2\x83\xa3") == 1);       // a keycap
  CHECK(backspace("\xe2\x9d\xa4\xef\xb8\x8f") == 0);         // heart, VS16
}

TEST_CASE("marks join the character before them for line breaking") {
  CHECK(StringUtilities::IsNoBreakBefore(static_cast<Character>(0x0301)));  // combining acute
  CHECK(StringUtilities::IsNoBreakBefore(static_cast<Character>(0x0E33)));  // Thai SARA AM
  CHECK(StringUtilities::IsNoBreakBefore(static_cast<Character>(0x1F3FD))); // skin tone
  CHECK(StringUtilities::IsNoBreakBefore(static_cast<Character>(0x200D)));
  CHECK_FALSE(StringUtilities::IsNoBreakBefore(static_cast<Character>('a')));
}

TEST_SUITE_END();
