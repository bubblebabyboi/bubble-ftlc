#include <fmt/format.h>
#include <fmt/ranges.h>
#include <vector>
#include <string>
#include <cstdio>
int main() {
    std::vector<int> v{1, 2, 3}; std::string s;
    for (int i = 0; i < 50; ++i) s += fmt::format("{:>8} {:#x} {:.3f} {}\n", i, i, i / 7.0, v);
    std::fputs(s.c_str(), stdout);
}
