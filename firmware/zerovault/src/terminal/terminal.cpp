#include "terminal.h"

#include <string.h>

#include "../crypto/crypto.h"
#include "../vault/text.h"

namespace zv {
namespace {

const char* inkCode(Ink c) {
  switch (c) {
    case Ink::Title: return "\x1b[1;36m";
    case Ink::Prompt: return "\x1b[1m";
    case Ink::Good: return "\x1b[32m";
    case Ink::Warn: return "\x1b[33m";
    case Ink::Bad: return "\x1b[31m";
    case Ink::Dim: return "\x1b[90m";
    case Ink::Plain: break;
  }
  return "";
}

}  // namespace

Term& Term::print(const char* s) { return print(s, strlen(s)); }

Term& Term::print(const char* s, size_t n) {
  if (n > space()) {
    overflow_ = true;
    return *this;
  }
  for (size_t i = 0; i < n; i++) {
    q_[(head_ + used_) % kQueue] = s[i];
    used_++;
  }
  return *this;
}

Term& Term::ink(Ink c, const char* s) {
  if (!color_ || c == Ink::Plain) return print(s);
  return print(inkCode(c)).print(s).print("\x1b[0m");
}

Term& Term::num(uint32_t v, size_t width) {
  char buf[11];
  size_t i = sizeof buf;
  do {
    buf[--i] = static_cast<char>('0' + v % 10);
    v /= 10;
  } while (v);
  for (size_t n = sizeof buf - i; n < width; n++) print(" ");
  return print(buf + i, sizeof buf - i);
}

Term& Term::nl(size_t count) {
  while (count--) print("\r\n");
  return *this;
}

bool Term::takeOverflow() {
  const bool o = overflow_;
  overflow_ = false;
  return o;
}

void Term::pump(Output& out) {
  while (used_) {
    size_t n = kQueue - head_;
    if (n > used_) n = used_;
    const size_t room = out.room();
    if (n > room) n = room;
    if (n == 0) return;
    out.write(reinterpret_cast<const uint8_t*>(q_ + head_), n);
    wipe(q_ + head_, n);
    head_ = (head_ + n) % kQueue;
    used_ -= n;
  }
}

void Term::clear() {
  wipe(q_, sizeof q_);
  head_ = used_ = 0;
  overflow_ = false;
}

LineEvent LineInput::feed(uint8_t b, Term& term, Echo echo) {
  const bool wasCr = afterCr_;
  afterCr_ = false;
  if (b == '\n' && wasCr) return LineEvent::None;  // second half of CRLF
  if (b == '\r' || b == '\n') {
    afterCr_ = b == '\r';
    esc_ = Esc::No;
    if (charStart_ != len_) control_ = true;  // unfinished UTF-8
    buf_[len_] = '\0';
    if (shown_ && echo == Echo::Full) showTyped(term);
    if (echo != Echo::None) term.nl();
    return LineEvent::Line;
  }
  switch (esc_) {
    case Esc::No: break;
    case Esc::Start:
      esc_ = b == '[' ? Esc::Csi : b == 'O' ? Esc::Ss3 : (b == ']' || b == 'P') ? Esc::String : Esc::No;
      return LineEvent::None;
    case Esc::Csi:
      if (b >= 0x40 && b <= 0x7E) esc_ = Esc::No;
      return LineEvent::None;
    case Esc::Ss3: esc_ = Esc::No; return LineEvent::None;
    case Esc::String:
      if (b == 0x07) esc_ = Esc::No;
      if (b == 0x1B) esc_ = Esc::Start;
      return LineEvent::None;
  }
  switch (b) {
    case 0x1B:
      esc_ = Esc::Start;
      escape_ = true;
      return LineEvent::None;
    case 0x03: return LineEvent::Interrupt;  // Ctrl-C
    case 0x08:
    case 0x7F: backspace(term); return LineEvent::None;
    default: put(b); return LineEvent::None;
  }
}

void LineInput::showTyped(Term& term) {
  if (!hasUnshown()) return;
  term.print(buf_ + shown_, charStart_ - shown_);
  shown_ = charStart_;
}

void LineInput::put(uint8_t b) {
  if (tooLong_) return;
  if (b < 0x20) {
    control_ = true;
    return;
  }
  if (len_ >= kLineMax) {
    tooLong_ = true;
    return;
  }
  buf_[len_++] = static_cast<char>(b);
  // Collect whole characters, so only complete, printable ones are echoed.
  const char* start = buf_ + charStart_;
  const size_t have = len_ - charStart_;
  uint32_t cp;
  if (decodeUtf8(start, have, &cp) == have && isPrintable(cp)) {
    charStart_ = len_;
    return;
  }
  const uint8_t lead = static_cast<uint8_t>(*start);
  const size_t need = (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : (lead & 0xF8) == 0xF0 ? 4 : 1;
  const bool broken = have > 1 && (b & 0xC0) != 0x80;
  if (have >= need || broken) {
    control_ = true;  // the line will be refused
    len_ = charStart_;
  }
}

void LineInput::backspace(Term& term) {
  if (tooLong_ || len_ == 0) return;
  while (len_ > 0) {
    const uint8_t c = static_cast<uint8_t>(buf_[--len_]);
    buf_[len_] = '\0';
    if ((c & 0xC0) != 0x80) break;
  }
  charStart_ = len_;
  if (shown_ > len_) {
    term.print("\b \b");
    shown_ = len_;
  }
}

void LineInput::clear() {
  wipe(buf_, sizeof buf_);
  len_ = charStart_ = shown_ = 0;
  tooLong_ = control_ = escape_ = false;
}

void LineInput::reset() {
  clear();
  afterCr_ = false;
  esc_ = Esc::No;
}

}  // namespace zv
