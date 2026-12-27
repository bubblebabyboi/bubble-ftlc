#include <nlohmann/json.hpp>
#include <iostream>
#include <map>
#include <vector>
#include <string>
using json = nlohmann::json;
struct P { std::string name; int qty; double px; };
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(P, name, qty, px)
int main() {
    std::vector<P> v; for (int i = 0; i < 100; ++i) v.push_back({"item" + std::to_string(i), i, i * 1.5});
    json j; j["items"] = v; j["meta"] = {{"n", v.size()}, {"ok", true}, {"none", nullptr}};
    std::string s = j.dump(2); json k = json::parse(s); double t = 0;
    for (auto& e : k["items"].get<std::vector<P>>()) t += e.qty * e.px;
    std::cout << s.size() << " " << t << " " << (j == k) << "\n";
}
