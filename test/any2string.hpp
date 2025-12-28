#pragma once
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iosfwd>
#include <optional>
#include <ostream>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace any2string {

// ---------- helpers & concepts ----------

template <typename T>
using decay_t = std::decay_t<T>;

template <template <class...> class Z, class T>
struct is_specialization_of : std::false_type {};
template <template <class...> class Z, class... Ts>
struct is_specialization_of<Z, Z<Ts...>> : std::true_type {};
template <template <class...> class Z, class T>
inline constexpr bool is_specialization_of_v = is_specialization_of<Z, decay_t<T>>::value;

template <typename T>
concept StreamInsertable = requires(std::ostream& os, const T& t) {
  { os << t } -> std::same_as<std::ostream&>;
};

template <typename T>
concept StringLike =
  std::same_as<decay_t<T>, std::string> ||
  std::same_as<decay_t<T>, std::string_view>;

template <typename T>
concept CStr =
  std::is_pointer_v<decay_t<T>> &&
  (std::same_as<std::remove_cv_t<std::remove_pointer_t<decay_t<T>>>, char> ||
   std::same_as<std::remove_cv_t<std::remove_pointer_t<decay_t<T>>>, signed char> ||
   std::same_as<std::remove_cv_t<std::remove_pointer_t<decay_t<T>>>, unsigned char>);

template <typename T>
concept RangeLike =
  std::ranges::range<T> && !StringLike<T> && !CStr<T>;

template <typename T>
concept TupleLike = requires {
  typename std::tuple_size<decay_t<T>>::type;
} && !RangeLike<T>;

template <typename T>
concept PairLike = TupleLike<T> && (std::tuple_size_v<decay_t<T>> == 2);

template <typename T>
concept OptionalLike = is_specialization_of_v<std::optional, T>;

template <typename T>
concept VariantLike = is_specialization_of_v<std::variant, T>;

template <typename T>
struct is_chrono_duration : std::false_type {};
template <class Rep, class Period>
struct is_chrono_duration<std::chrono::duration<Rep, Period>> : std::true_type {};
template <typename T>
inline constexpr bool is_chrono_duration_v = is_chrono_duration<decay_t<T>>::value;

template <typename T>
struct is_chrono_time_point : std::false_type {};
template <class Clock, class Duration>
struct is_chrono_time_point<std::chrono::time_point<Clock, Duration>> : std::true_type {};
template <typename T>
inline constexpr bool is_chrono_time_point_v = is_chrono_time_point<decay_t<T>>::value;

// 8-bit integer aliases often print as chars; print numerically instead
template <typename T>
inline constexpr bool is_i8_or_u8_v =
  std::same_as<decay_t<T>, std::int8_t> || std::same_as<decay_t<T>, std::uint8_t>;

// ---------- forward decl ----------
template <typename T>
void append(std::ostream& os, const T& v);

// ---------- small printers ----------

inline void append(std::ostream& os, std::nullptr_t) {
  os << "null";
}

inline void append(std::ostream& os, bool v) {
  os << (v ? "true" : "false");
}

inline void append(std::ostream& os, char c) {
  os << '\'' << c << '\'';
}
inline void append(std::ostream& os, signed char c) {
  os << static_cast<int>(c);
}
inline void append(std::ostream& os, unsigned char c) {
  os << static_cast<unsigned int>(c);
}
inline void append(std::ostream& os, std::byte b) {
  os << static_cast<unsigned int>(std::to_integer<unsigned char>(b));
}

template <typename T>
requires (std::is_integral_v<decay_t<T>> && !std::same_as<decay_t<T>, bool> && !std::same_as<decay_t<T>, char> &&
          !std::same_as<decay_t<T>, signed char> && !std::same_as<decay_t<T>, unsigned char> && !is_i8_or_u8_v<T>)
inline void append(std::ostream& os, const T& v) {
  os << v;
}

template <typename T>
requires std::is_floating_point_v<decay_t<T>>
inline void append(std::ostream& os, const T& v) {
  // Respect current stream formatters (precision, fixed/scientific) set by caller
  os << v;
}

inline void append(std::ostream& os, std::string_view sv) {
  os << '"' << sv << '"';
}

inline void append(std::ostream& os, const std::string& s) {
  append(os, std::string_view{s});
}

inline void append(std::ostream& os, const char* s) {
  if (s) append(os, std::string_view{s});
  else os << "null";
}

inline void append(std::ostream& os, char* s) {
  append(os, const_cast<const char*>(s));
}

template <typename T>
requires std::is_enum_v<decay_t<T>>
inline void append(std::ostream& os, const T& e) {
  if constexpr (StreamInsertable<T>) {
    os << e;
  } else {
    using U = std::underlying_type_t<decay_t<T>>;
    os << static_cast<U>(e);
  }
}

template <typename T>
requires std::is_pointer_v<decay_t<T>> && (!CStr<T>)
inline void append(std::ostream& os, const T& p) {
  if (!p) { os << "null"; return; }
  os << p; // address
}

// ---------- chrono ----------
template <class Rep, class Period>
inline void append(std::ostream& os, const std::chrono::duration<Rep, Period>& d) {
  os << d.count() << " [" << Period::num << "/" << Period::den << "s]";
}

template <class Clock, class Dur>
inline void append(std::ostream& os, const std::chrono::time_point<Clock, Dur>& tp) {
  os << "tp(";
  append(os, tp.time_since_epoch());
  os << ")";
}

// ---------- tuple/pair ----------
template <typename T, std::size_t... I>
inline void append_tuple_impl(std::ostream& os, const T& tup, std::index_sequence<I...>) {
  os << '(';
  bool first = true;
  ((first ? (first = false, append(os, std::get<I>(tup)))
          : (os << ", ", append(os, std::get<I>(tup)))), ...);
  os << ')';
}

template <typename T>
requires TupleLike<T>
inline void append(std::ostream& os, const T& tup) {
  append_tuple_impl(os, tup, std::make_index_sequence<std::tuple_size_v<decay_t<T>>>{});
}

// ---------- optional ----------
template <typename T>
requires OptionalLike<T>
inline void append(std::ostream& os, const T& opt) {
  if (opt) { os << "optional("; append(os, *opt); os << ')'; }
  else { os << "nullopt"; }
}

// ---------- variant ----------
template <typename T>
requires VariantLike<T>
inline void append(std::ostream& os, const T& var) {
  std::visit([&](const auto& alt){
    os << "variant(";
    append(os, alt);
    os << ')';
  }, var);
}

// ---------- ranges/containers ----------
template <RangeLike R>
inline void append(std::ostream& os, const R& r) {
  using V = std::ranges::range_value_t<R>;
  if constexpr (PairLike<V>) {
    os << '{';
    bool first = true;
    for (const auto& kv : r) {
      if (!first) os << ", ";
      first = false;
      os << '{';
      append(os, std::get<0>(kv));
      os << ": ";
      append(os, std::get<1>(kv));
      os << '}';
    }
    os << '}';
  } else {
    os << '[';
    bool first = true;
    for (const auto& x : r) {
      if (!first) os << ", ";
      first = false;
      append(os, x);
    }
    os << ']';
  }
}

// ---------- general fallback ----------
template <typename T>
inline void append(std::ostream& os, const T& v) {
  if constexpr (is_chrono_duration_v<T>) {
    append(os, static_cast<const decay_t<T>&>(v));
  } else if constexpr (is_chrono_time_point_v<T>) {
    append(os, static_cast<const decay_t<T>&>(v));
  } else if constexpr (StreamInsertable<T>) {
    os << v;
  } else if constexpr (is_i8_or_u8_v<T>) {
    os << static_cast<int>(v);
  } else {
    // Last resort
    os << "<unprintable type>";
  }
}

// Convenience: get a std::string for any value
template <typename T>
std::string to_string_any(const T& v) {
  std::ostringstream oss;
  append(oss, v);
  return std::move(oss).str();
}

} // namespace any2string
