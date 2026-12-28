#include "rig.h"

using namespace zv;

namespace {

struct Collected {
  std::vector<std::string> lines;
  std::vector<bool> bad, tooLong;
  int interrupts = 0;
  std::string echoed;
};

// `slow` is a person typing key by key; otherwise whole lines arrive at once.
Collected collect(const std::string& bytes, Echo echo = Echo::Full, bool slow = true) {
  Collected c;
  LineInput in;
  Term t;
  CaptureOutput out;
  for (char b : bytes) {
    const LineEvent e = in.feed(static_cast<uint8_t>(b), t, echo);
    if (e == LineEvent::Line) {
      c.lines.emplace_back(in.text(), in.length());
      c.bad.push_back(in.hasControl());
      c.tooLong.push_back(in.tooLong());
      in.clear();
    } else if (e == LineEvent::Interrupt) {
      c.interrupts++;
      in.clear();
    }
    if (slow && echo == Echo::Full) in.showTyped(t);
    while (!t.idle()) t.pump(out);
  }
  c.echoed = out.text;
  return c;
}

using V = std::vector<std::string>;

}  // namespace

TEST(line_endings) {
  CHECK(collect("a\rb\r").lines == V({"a", "b"}));
  CHECK(collect("a\nb\n").lines == V({"a", "b"}));
  CHECK(collect("a\r\nb\r\n").lines == V({"a", "b"}));
  CHECK(collect("\r\n\r\n").lines == V({"", ""}));
  CHECK(collect("\n\n").lines == V({"", ""}));
  CHECK(collect("\r\r").lines == V({"", ""}));
  CHECK(collect("a\r\n\nb\n").lines == V({"a", "", "b"}));
}

TEST(backspace_and_utf8) {
  CHECK(collect("abx\x7f" "c\n").lines == V({"abc"}));
  CHECK(collect("abx\x08" "c\n").lines == V({"abc"}));
  CHECK(collect("\x7f\x7f" "ok\n").lines == V({"ok"}));
  CHECK(collect("h\xC3\xA9\x7fi\n").lines == V({"hi"}));               // one key, two bytes
  CHECK(collect("\xF0\x9F\x94\x91\x7fx\n").lines == V({"x"}));
  CHECK(collect("ab\x7f\n").echoed == "ab\b \b\r\n");
  CHECK(collect("secret\x7f\n", Echo::Newline).echoed == "\r\n");
  CHECK(collect("secret\n", Echo::None).echoed.empty());
  // Phone apps send whole lines and show them themselves.
  CHECK(collect("list\r\nab\x7f" "c\r\n", Echo::Full, false).echoed == "\r\n\r\n");
}

TEST(escape_sequences_are_dropped) {
  CHECK(collect("a\x1b[Ab\n").lines == V({"ab"}));        // arrow key
  CHECK(collect("a\x1b[1;5Cb\n").lines == V({"ab"}));
  CHECK(collect("a\x1bOPb\n").lines == V({"ab"}));        // F1
  CHECK(collect("a\x1b]0;title\x07" "b\n").lines == V({"ab"}));
  CHECK(collect("a\x1b]0;t\x1b\\b\n").lines == V({"ab"}));
  CHECK(collect("a\x1b[\nb\n").lines == V({"a", "b"}));   // a line end always wins
  CHECK(!has(collect("\x1b[31mred\n").echoed, "\x1b"));
}

TEST(bad_and_overlong_input) {
  auto c = collect("a\tb\nok\n");
  CHECK(c.bad == std::vector<bool>({true, false}));
  c = collect("a\xFFz\n\xC3\nx\xE2\x80\xAEy\n\xC2\x9B" "1m\n");
  CHECK(c.bad == std::vector<bool>({true, true, true, true}));
  for (char b : c.echoed) CHECK(static_cast<uint8_t>(b) < 0x80);  // nothing odd echoed back
  const std::string max(kLineMax, 'x');
  c = collect(max + "\n" + max + "y\nnext\n");
  CHECK(c.tooLong == std::vector<bool>({false, true, false}));
  CHECK(c.lines[0] == max && c.lines[2] == "next");
  CHECK(collect("abc\x03" "d\n").interrupts == 1);
  // Random bytes never crash it.
  std::mt19937 r(11);
  std::string junk;
  for (int i = 0; i < 200000; i++) junk += static_cast<char>(r());
  CHECK(!collect(junk).lines.empty());
}

TEST(output_queue_never_blocks_and_wipes) {
  Term t;
  CaptureOutput out;
  out.stalled = true;
  for (int i = 0; i < 1000; i++) t.line("0123456789");
  t.pump(out);
  CHECK(t.takeOverflow());
  out.stalled = false;
  while (!t.idle()) t.pump(out);
  for (const auto& l : lines(out.text)) CHECK(l.empty() || l == "0123456789" || l.size() < 11);
  const std::string raw(reinterpret_cast<const char*>(&t), sizeof t);
  CHECK(!has(raw, "456"));
}
