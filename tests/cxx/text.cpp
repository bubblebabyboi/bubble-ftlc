// Strings, streams, std::format, numbers to text and back, dates, regular expressions.
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <iomanip>
#include <iostream>
#include <limits>
#include <print>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace std::literals;
struct Point { int x, y; };
template <> struct std::formatter<Point> : std::formatter<int> {
    auto format(const Point& p, auto& to) const { auto out = std::format_to(to.out(), "("); to.advance_to(out); out = std::formatter<int>::format(p.x, to); out = std::format_to(out, "|"); to.advance_to(out); out = std::formatter<int>::format(p.y, to); return std::format_to(out, ")"); }
};
std::ostream& operator<<(std::ostream& out, const Point& p) { return out << '<' << p.x << ',' << p.y << '>'; }
std::istream& operator>>(std::istream& in, Point& p) { char c; return in >> p.x >> c >> p.y; }

template <class T> [[gnu::noinline]] void round_trip(std::initializer_list<T> list) {
    char text[400];
    for (T v : list) {
        auto end = std::to_chars(text, text + sizeof text, v).ptr;
        T back{};
        auto [at, error] = std::from_chars(text, end, back);
        std::print("{}{} ", std::string_view(text, end), at == end && error == std::errc() && back == v ? "" : "?");
    }
    std::println("");
}
using Double = std::numeric_limits<double>;
using Float = std::numeric_limits<float>;

int main() {
    std::string s = "short";
    s += " and then"s + ' ' + std::string(3, '.') + " long enough for the heap", s.insert(5, "er"), s.erase(0, 2), s.replace(0, 3, "SH");
    std::println("{} {} {} {} {}", s, s.size(), s.find("long"), s.rfind('e'), s.substr(3, 6));
    std::println("{} {} {} {}", s.find_first_of("xyz.", 0), s.find_last_not_of("aeph"), s.starts_with("SH"), "abc"sv < "abd"sv);
    std::vector<std::string> words{"pear", "fig", "apple", "banana, which is a longer word", ""};
    std::sort(words.begin(), words.end()), words.erase(words.begin()), std::swap(words[0], words[1]);
    std::string joined;
    for (auto& w : words) joined += w + ";";
    std::println("{} {}", joined, std::u16string(u"\u20ac\u00e9").size() + std::u32string(5, U'x').size() + L"wide"s.size());

    std::println("{:d} {:+} {:#x} {:#010b} {:o} {:>6}|{:<6}|{:^6}|{:*^7} {:c} {:06}", 42, 42, 255, 5, 8, 1, 2, 3, "mid", 'x', -42);
    std::println("{} {} {} {} {}", std::numeric_limits<long>::min(), ~0ul, (signed char)-5, true, static_cast<unsigned char>(200));
    std::println("{} {:.3f} {:e} {:g} {:10.2f}|{:<10.1e}|{:a} {}", 0.1, 3.14159, 12345.678, 1e-10, -2.5, 1e100, 1.0, 1.5f);
    std::println("{} {} {} {:.0f} {} {}", Double::infinity(), -Double::infinity(), Double::quiet_NaN(), 0.5, -0.0, 1e23);
    std::println("{:{}.{}} {:?} {:s} {} {:4}", "cut this", 10, 3, "a\t\"b\"", "x"sv, Point{1, -2}, Point{3, 4});
    std::println("{1} {0} {1:>4} {{}}", "a", 5);
    try { (void)std::vformat("{:d}", std::make_format_args("text")); } catch (const std::format_error&) { std::print("format error "); }
    std::println("{} {:%Y-%m-%d} {:%H:%M:%S} {}", std::chrono::sys_days(2024y / 2 / 29).time_since_epoch().count(), std::chrono::sys_days(2024y / 2 / 29) + std::chrono::days(366), 3725s, 1500ms);

    round_trip<double>({0, -0.0, 1, 0.1, 1.0 / 3, 1e300, 5e-324, Double::max(), Double::min(), 123456789012345678.0, 2.2250738585072011e-308, 9007199254740993.0, -1e22, 1e23});
    round_trip<float>({0, 0.1f, 16777216, 1.17549435e-38f, 1e-45f, Float::max(), 3.4e10f, -2.5f});
    round_trip<int>({0, 7, -10, 2147483647, -2147483647 - 1}), round_trip<long>({1l << 62, -99}), round_trip<unsigned long>({~0ul}), round_trip<short>({-32768, 300});
    std::println("{} {} {} {}", std::stod("1.25e3"), std::stoi("ff", nullptr, 16), std::stol("-0777", nullptr, 0), std::to_string(1.5f) + std::to_string(-7l));
    int n = 5;
    const char bad[] = "99999999999";
    std::println("{} {}", std::from_chars(bad, bad + 11, n).ec == std::errc::result_out_of_range, n);

    std::cout << std::hex << 255 << ' ' << std::showbase << 255 << std::dec << ' ' << std::setw(6) << std::setfill('.') << 42 << ' ' << std::left << std::setw(5) << -1 << std::right << '\n';
    std::cout << std::fixed << std::setprecision(3) << 3.14159 << ' ' << std::scientific << 12345.678 << ' ' << std::defaultfloat << 1e-5 << ' ' << 1.0f / 3 << ' ' << std::boolalpha << true << ' ' << Point{1, 2} << std::endl;
    std::istringstream in("12 0x1f 3.5e2 word x 7,8 rest of the line\nnext 99999999999");
    int a = 0, b = 0, c = 0; double d = 0; std::string w, rest; char x = 0; Point p{};
    in >> a >> std::hex >> b >> std::dec >> d >> w >> x >> p, std::getline(in >> std::ws, rest), in >> w >> c;
    std::cout << a << ' ' << b << ' ' << d << ' ' << w << ' ' << x << ' ' << p << ' ' << rest << ' ' << c << ' ' << in.fail() << in.eof() << '\n';
    std::stringstream both;
    both << 1.5 << ' ' << "two" << ' ' << 3L << ' ' << std::quoted("a \"b\"");
    double first; std::string two, quoted; long three;
    both >> first >> two >> three >> std::quoted(quoted);
    std::cout << first + three << two << quoted << ' ' << both.str().size() << '\n';

    const std::regex mail(R"((\w+)@(\w+)\.(com|org))");
    const std::string text = "ann@site.com, bob@place.org and no@where";
    for (std::sregex_iterator i(text.begin(), text.end(), mail), end; i != end; ++i) std::cout << (*i)[1] << '/' << (*i)[3] << ' ';
    std::cout << std::regex_replace(text, mail, "$2") << ' ' << std::regex_match("aaab", std::regex("a*b")) << std::regex_search("xyz", std::regex("^y")) << '\n';
}
