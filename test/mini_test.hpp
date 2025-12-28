#pragma once
// mini_test.hpp - a small, production-leaning C++ test framework (header-only)
//
// Features
// - Test macros: MI_EXPECT_* and MI_ASSERT_*
// - Suites via TEST_SUITE(SuiteName, TestName) -> registers as "SuiteName.TestName"
// - Filters: --filter=<substring or *glob*>, list tests: --list
// - Colors (auto/yes/no): --color=auto|yes|no
// - Repeat/shuffle/seed: --repeat=N --shuffle --seed=1234
// - JUnit XML: --junit=report.xml
// - JSON summary: --json=summary.json
// - Fail-fast: --fail-fast
// - Timing per test, total time
// - Scoped trace context: MI_SCOPED_TRACE("msg")
// - Pretty value printing via any2string::to_string_any
//
// Usage:
//   1) Include this header in your test TU(s).
//   2) Either: (a) provide your own main() and call mini::Runner::instance().run(argc, argv);
//              (b) compile/link mini_main.cpp supplied alongside.
//   3) Write tests using TEST_SUITE(Suite, Name).
//
// This file is header-only for easy drop-in; implementation is contained within.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// For pretty-printing values in failures
#include "any2string.hpp"

#if defined(_WIN32)
#  include <io.h>
#  define MINI_TEST_ISATTY _isatty(_fileno(stdout))
#else
#  include <unistd.h>
#  define MINI_TEST_ISATTY isatty(fileno(stdout))
#endif

namespace mini {

// ----------------------------- Core types ------------------------------------

struct Failure {
  std::string test;
  std::string file;
  int line{};
  std::string expr;
  std::string msg;
};

struct TestCase {
  std::string name;
  std::function<void()> fn;
};

struct Result {
  int run{0};
  int failed{0};
  std::vector<Failure> failures;
  std::chrono::nanoseconds total_time{0};
};

// Used to abort a single test on MI_ASSERT_* failures
struct AbortTest : public std::exception {
  const char* what() const noexcept override { return "mini::AbortTest"; }
};

// ----------------------------- Registry --------------------------------------

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> r;
  return r;
}

inline void add(std::string name, std::function<void()> fn) {
  registry().push_back(TestCase{std::move(name), std::move(fn)});
}

// ----------------------------- Options / Runner ------------------------------

enum class ColorMode { Auto, Yes, No };

struct Options {
  std::string filter;              // substring or *glob*
  bool list = false;
  ColorMode color = ColorMode::Auto;
  int repeat = 1;
  bool shuffle = false;
  uint32_t seed = 0;
  bool fail_fast = false;
  std::optional<std::string> junit_path;
  std::optional<std::string> json_path;
};

inline bool is_glob_match(std::string_view pat, std::string_view s) {
  // very small glob: '*' matches any seq; other chars match literally
  size_t p = 0, q = 0, star = std::string::npos, mark = 0;
  while (q < s.size()) {
    if (p < pat.size() && (pat[p] == '?' || pat[p] == s[q])) { ++p; ++q; }
    else if (p < pat.size() && pat[p] == '*') { star = p++; mark = q; }
    else if (star != std::string::npos) { p = star + 1; q = ++mark; }
    else { return false; }
  }
  while (p < pat.size() && pat[p] == '*') ++p;
  return p == pat.size();
}

inline bool maybe_glob(std::string_view f) {
  return f.find('*') != std::string_view::npos || f.find('?') != std::string_view::npos;
}

class Runner {
 public:
  static Runner& instance() {
    static Runner r;
    return r;
  }

  int run(int argc, char** argv) {
    parse_cli(argc, argv);

    // list & exit
    if (opt.list) {
      for (auto& t : registry()) {
        if (should_run_(t.name)) std::cout << t.name << '\n';
      }
      return 0;
    }

    // prepare order
    std::vector<size_t> order(registry().size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    if (opt.shuffle) {
      std::mt19937 rng(opt.seed ? opt.seed : mk_seed_());
      std::shuffle(order.begin(), order.end(), rng);
    }

    Result res;
    res.run = 0;
    auto suite_start = Clock::now();

    for (int rep = 0; rep < std::max(1, opt.repeat); ++rep) {
      for (size_t idx : order) {
        const auto& tc = registry()[idx];
        if (!should_run_(tc.name)) continue;
        current_test_ = tc.name.c_str();

        auto t0 = Clock::now();
        try {
          ++res.run;
          tc.fn();
        } catch (const AbortTest&) {
          // already recorded
        } catch (const std::exception& e) {
          record_fail("<uncaught exception>", e.what());
          ++res.failed;
        } catch (...) {
          record_fail("<uncaught exception>", "unknown");
          ++res.failed;
        }
        auto t1 = Clock::now();
        auto dt = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0);
        per_test_time[tc.name] += dt;
      }
      if (opt.fail_fast && res.failed > 0) break;
    }

    res.failures = std::move(failures);
    res.failed = static_cast<int>(res.failures.size());
    res.total_time = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - suite_start);

    // report
    print_summary_(res);
    if (opt.junit_path) write_junit_(res, *opt.junit_path);
    if (opt.json_path) write_json_(res, *opt.json_path);
    return res.failed == 0 ? 0 : 1;
  }

  // Assertion recording API
  void record_fail(const char* file, int line, const char* expr, std::string msg) {
    Failure f;
    f.test = current_test_ ? current_test_ : "(unknown)";
    f.file = file;
    f.line = line;
    f.expr = expr;
    f.msg  = std::move(msg);
    failures.push_back(std::move(f));
  }

  // scoped trace stack
  void push_trace(std::string s) { trace_stack.push_back(std::move(s)); }
  void pop_trace() { if (!trace_stack.empty()) trace_stack.pop_back(); }
  std::string current_trace() const {
    if (trace_stack.empty()) return {};
    std::ostringstream os;
    bool first = true;
    for (auto& t : trace_stack) {
      if (!first) os << " | ";
      first = false;
      os << t;
    }
    return os.str();
  }

  const Options& options() const { return opt; }

  // thread-local current test name visible to macros
  thread_local static const char* current_test_;

 private:
  using Clock = std::chrono::steady_clock;

  Runner() = default;

  static uint32_t mk_seed_() {
    std::random_device rd;
    return (static_cast<uint32_t>(rd()) ^ 0xC0FFEEu);
  }

  [[noreturn]] void record_fail(const char* file, const char* what) {
    Failure f;
    f.test = current_test_ ? current_test_ : "(unknown)";
    f.file = file;
    f.line = 0;
    f.expr = "";
    f.msg  = std::string("uncaught: ") + what;
    failures.push_back(std::move(f));
    throw AbortTest();
  }

  void parse_cli(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
      std::string a = argv[i];
      auto take_value = [&](const char* prefix) -> std::optional<std::string> {
        if (a.rfind(prefix, 0) == 0) {
          return a.substr(std::char_traits<char>::length(prefix));
        }
        return std::nullopt;
      };
      if (a == "--list") { opt.list = true; }
      else if (a == "--shuffle") { opt.shuffle = true; }
      else if (a == "--fail-fast") { opt.fail_fast = true; }
      else if (auto v = take_value("--filter=")) { opt.filter = *v; }
      else if (auto v = take_value("--repeat=")) { opt.repeat = std::max(1, std::stoi(*v)); }
      else if (auto v = take_value("--seed=")) { opt.seed = static_cast<uint32_t>(std::stoul(*v)); }
      else if (auto v = take_value("--junit=")) { opt.junit_path = *v; }
      else if (auto v = take_value("--json="))  { opt.json_path  = *v; }
      else if (auto v = take_value("--color=")) {
        if (*v == "yes") opt.color = ColorMode::Yes;
        else if (*v == "no") opt.color = ColorMode::No;
        else opt.color = ColorMode::Auto;
      } else {
        // compatibility: bare arg = filter substring
        if (opt.filter.empty()) opt.filter = a;
      }
    }
  }

  bool should_run_(const std::string& test_name) const {
    if (opt.filter.empty()) return true;
    if (maybe_glob(opt.filter)) return is_glob_match(opt.filter, test_name);
    return test_name.find(opt.filter) != std::string::npos;
  }

  static std::string esc_(std::string_view s) {
    std::string o; o.reserve(s.size());
    for (char c : s) {
      switch (c) {
        case '&':  o += "&amp;"; break;
        case '<':  o += "&lt;";  break;
        case '>':  o += "&gt;";  break;
        case '\'': o += "&apos;";break;
        case '"':  o += "&quot;";break;
        default:   o.push_back(c);
      }
    }
    return o;
  }

  void write_junit_(const Result& r, const std::string& path) {
    std::ostringstream os;
    os << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    os << "<testsuite tests=\"" << r.run << "\" failures=\"" << r.failed << "\">\n";
    for (const auto& t : registry()) {
      // Only include tests that ran (filtered)
      if (!should_run_(t.name)) continue;
      os << "  <testcase name=\"" << esc_(t.name) << "\" time=\""
         << std::fixed << std::setprecision(6)
         << (per_test_time[t.name].count() / 1e9) << "\">";
      auto it = std::find_if(failures.begin(), failures.end(), [&](const Failure& f){ return f.test==t.name; });
      if (it != failures.end()) {
        os << "<failure message=\"" << esc_(it->expr) << "\"><![CDATA[" << it->file << ":" << it->line
           << " " << it->msg << "]]></failure>";
      }
      os << "</testcase>\n";
    }
    os << "</testsuite>\n";

    FILE* f = fopen(path.c_str(), "wb");
    if (f) {
      auto s = os.str();
      fwrite(s.data(), 1, s.size(), f);
      fclose(f);
    } else {
      std::cerr << "mini: failed to write junit file: " << path << "\n";
    }
  }

  void write_json_(const Result& r, const std::string& path) {
    auto q = [](std::string s){ // minimal JSON string escaper
      std::string o; o.reserve(s.size()+2);
      o.push_back('"');
      for (char c: s) {
        switch(c){
          case '\\': o += "\\\\"; break;
          case '"':  o += "\\\""; break;
          case '\n': o += "\\n";  break;
          case '\r': o += "\\r";  break;
          case '\t': o += "\\t";  break;
          default:   o.push_back(c);
        }
      }
      o.push_back('"'); return o;
    };

    std::ostringstream os;
    os << "{";
    os << "\"run\":" << r.run << ",";
    os << "\"failed\":" << r.failed << ",";
    os << "\"total_time_ns\":" << r.total_time.count() << ",";
    os << "\"tests\":[";
    bool first = true;
    for (const auto& t : registry()) {
      if (!should_run_(t.name)) continue;
      if (!first) os << ","; first = false;
      os << "{";
      os << "\"name\":" << q(t.name) << ",";
      os << "\"time_ns\":" << per_test_time[t.name].count() << ",";
      auto it = std::find_if(failures.begin(), failures.end(), [&](const Failure& f){ return f.test==t.name; });
      if (it != failures.end()) {
        os << "\"failure\":{"
           << "\"file\":" << q(it->file) << ","
           << "\"line\":" << it->line << ","
           << "\"expr\":" << q(it->expr) << ","
           << "\"msg\":"  << q(it->msg)  << "}";
      } else {
        os << "\"failure\":null";
      }
      os << "}";
    }
    os << "]}";
    FILE* f = fopen(path.c_str(), "wb");
    if (f) {
      auto s = os.str();
      fwrite(s.data(), 1, s.size(), f);
      fclose(f);
    } else {
      std::cerr << "mini: failed to write json file: " << path << "\n";
    }
  }

  static bool use_color_(ColorMode m) {
    if (m == ColorMode::Yes) return true;
    if (m == ColorMode::No)  return false;
    return MINI_TEST_ISATTY;
  }

  void print_summary_(const Result& r) const {
    const bool color = use_color_(opt.color);
    auto green = [&](std::string s){ return color ? "\x1b[32m"+s+"\x1b[0m" : s; };
    auto red   = [&](std::string s){ return color ? "\x1b[31m"+s+"\x1b[0m" : s; };
    auto yellow= [&](std::string s){ return color ? "\x1b[33m"+s+"\x1b[0m" : s; };

    std::cout << "Ran " << r.run << " test" << (r.run==1? "" : "s");
    if (!opt.filter.empty()) std::cout << " (filter: \"" << opt.filter << "\")";
    std::cout << " in " << std::fixed << std::setprecision(3)
              << (r.total_time.count()/1e9) << "s\n";

    if (r.failed == 0) {
      std::cout << green("[ OK ]") << " All tests passed\n";
      return;
    }
    std::cout << red("[FAIL] ") << r.failed << " failure" << (r.failed==1? "" : "s") << "\n\n";
    for (const auto& f : r.failures) {
      std::cout << yellow(f.test) << ":\n  " << f.file << ":" << f.line
                << "  " << f.expr << "\n  " << f.msg;
      auto tr = current_trace();
      if (!tr.empty()) std::cout << "\n  trace: " << tr;
      std::cout << "\n\n";
    }
  }

  // state
  Options opt;
  std::vector<Failure> failures;
  mutable std::map<std::string, std::chrono::nanoseconds> per_test_time;
  std::vector<std::string> trace_stack;
};

inline thread_local const char* Runner::current_test_ = nullptr;

// ----------------------------- Assertions & helpers --------------------------

template <class A, class B>
inline std::string to_str_cmp(const A& a, const B& b) {
  std::ostringstream os;
  os << "lhs=" << any2string::to_string_any(a) << " rhs=" << any2string::to_string_any(b);
  return os.str();
}

#define MI__RECORD_FAIL(file,line,expr,msg) ::mini::Runner::instance().record_fail((file),(line),(expr),(msg))
#define MI__CURRENT_TEST() (::mini::Runner::current_test_)

#define MI_EXPECT_TRUE(expr) \
  do { if (!(expr)) MI__RECORD_FAIL(__FILE__, __LINE__, #expr, "expected true"); } while(0)

#define MI_EXPECT_FALSE(expr) \
  do { if ((expr)) MI__RECORD_FAIL(__FILE__, __LINE__, #expr, "expected false"); } while(0)

#define MI_EXPECT_EQ(a,b) \
  do { auto _va=(a); auto _vb=(b); if (!((_va)==(_vb))) MI__RECORD_FAIL(__FILE__, __LINE__, #a " == " #b, ::mini::to_str_cmp(_va,_vb)); } while(0)

#define MI_EXPECT_NE(a,b) \
  do { auto _va=(a); auto _vb=(b); if (((_va)==(_vb))) MI__RECORD_FAIL(__FILE__, __LINE__, #a " != " #b, ::mini::to_str_cmp(_va,_vb)); } while(0)

#define MI_EXPECT_THROW(stmt, ex_type) \
  do { bool _ok=false; try { stmt; } catch (const ex_type&) { _ok=true; } catch (...) {} \
       if(!_ok) MI__RECORD_FAIL(__FILE__, __LINE__, #stmt, std::string("expected throw: ")+#ex_type); } while(0)

#define MI_EXPECT_NO_THROW(stmt) \
  do { bool _ok=true; try { stmt; } catch (...) { _ok=false; } \
       if(!_ok) MI__RECORD_FAIL(__FILE__, __LINE__, #stmt, "expected no throw"); } while(0)

#define MI_EXPECT_NEAR(a,b,abs_tol) \
  do { auto _va=(a); auto _vb=(b); auto _tol=(abs_tol); \
       using std::abs; if (!(abs((_va)-(_vb)) <= (_tol))) \
         MI__RECORD_FAIL(__FILE__, __LINE__, #a " ~= " #b, ::mini::to_str_cmp(_va,_vb) + " tol=" + any2string::to_string_any(_tol)); } while(0)

// ASSERT_* => abort current test
#define MI__FATAL_FAIL(file,line,expr,msg) do { MI__RECORD_FAIL((file),(line),(expr),(msg)); throw ::mini::AbortTest(); } while(0)

#define MI_ASSERT_TRUE(expr) \
  do { if (!(expr)) MI__FATAL_FAIL(__FILE__, __LINE__, #expr, "expected true (fatal)"); } while(0)

#define MI_ASSERT_EQ(a,b) \
  do { auto _va=(a); auto _vb=(b); if (!((_va)==(_vb))) MI__FATAL_FAIL(__FILE__, __LINE__, #a " == " #b, ::mini::to_str_cmp(_va,_vb)); } while(0)

// TEST_SUITE(Suite, Name) -> "Suite.Name"
#define TEST_SUITE(Suite, Name) \
  static void test_fn_##Suite##_##Name(); \
  struct Reg_##Suite##_##Name { Reg_##Suite##_##Name(){ ::mini::add(#Suite "." #Name, test_fn_##Suite##_##Name);} } reg_##Suite##_##Name; \
  static void test_fn_##Suite##_##Name()

// Scoped trace helper
struct ScopedTrace {
  explicit ScopedTrace(std::string s) { Runner::instance().push_trace(std::move(s)); }
  ~ScopedTrace() { Runner::instance().pop_trace(); }
};
#define MI_SCOPED_TRACE(msg) ::mini::ScopedTrace mi_scoped_trace_##__LINE__{ (std::ostringstream() << msg).str() }

} // namespace mini
