// Line input and formatted output for a plain scrolling terminal.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../common/platform.h"

namespace zv {

// Longest line accepted: `lights morse` and a 128-byte passphrase both fit.
constexpr size_t kLineMax = 160;

enum class Ink : uint8_t { Plain, Title, Prompt, Good, Warn, Bad, Dim };

// Output is queued and leaves only as fast as the other side reads it, so
// nothing here ever blocks. The queue can hold secrets; bytes are wiped as
// they are sent.
class Term {
 public:
  void setColor(bool on) { color_ = on; }
  bool color() const { return color_; }

  Term& print(const char* s);
  Term& print(const char* s, size_t n);
  Term& ink(Ink c, const char* s);  // coloured, then back to plain
  Term& num(uint32_t v, size_t width = 0);
  Term& nl(size_t count = 1);
  Term& line(const char* s) { return print(s).nl(); }
  Term& line(Ink c, const char* s) { return ink(c, s).nl(); }

  size_t space() const { return kQueue - used_; }
  bool idle() const { return used_ == 0; }
  // True if something had to be thrown away since the last call.
  bool takeOverflow();
  void pump(Output& out);
  void clear();

 private:
  static constexpr size_t kQueue = 4096;
  char q_[kQueue] = {};
  size_t head_ = 0, used_ = 0;
  bool color_ = true, overflow_ = false;
};

enum class Echo : uint8_t {
  Full,     // show what is typed
  Newline,  // secrets: only move to the next line
  None,     // pasted backup
};

enum class LineEvent : uint8_t { None, Line, Interrupt };

class LineInput {
 public:
  // Accepts CR, LF or CRLF as one line end, even when split across reads.
  // Handles backspace, drops escape sequences, and notes anything it dropped.
  LineEvent feed(uint8_t b, Term& term, Echo echo);

  // Valid after feed() returned Line, until clear().
  char* text() { return buf_; }
  size_t length() const { return len_; }
  bool tooLong() const { return tooLong_; }      // text is incomplete
  bool hasControl() const { return control_; }   // a control character or bad UTF-8
  bool hasEscape() const { return escape_; }     // an escape sequence was removed
  bool empty() const { return len_ == 0 && !tooLong_ && !control_; }

  void clear();
  void reset();  // also forgets a pending CR and escape sequence

 private:
  enum class Esc : uint8_t { No, Start, Csi, Ss3, String };
  void put(uint8_t b, Term& term, Echo echo);
  void backspace(Term& term, Echo echo);

  char buf_[kLineMax + 1] = {};
  size_t len_ = 0;
  size_t charStart_ = 0;  // where an unfinished UTF-8 character begins
  bool tooLong_ = false, control_ = false, escape_ = false, afterCr_ = false;
  Esc esc_ = Esc::No;
};

}  // namespace zv
