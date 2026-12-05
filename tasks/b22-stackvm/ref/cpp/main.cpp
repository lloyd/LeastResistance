#include <array>
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

int main() {
    const std::map<std::string, size_t> pops = {
        {"pop", 1}, {"dup", 1}, {"neg", 1}, {"not", 1}, {"jz", 1}, {"jnz", 1}, {"store", 1}, {"print", 1},
        {"swap", 2}, {"over", 2}, {"add", 2}, {"sub", 2}, {"mul", 2}, {"div", 2}, {"mod", 2}, {"eq", 2},
        {"lt", 2}, {"gt", 2}};
    const std::set<std::string> withArg = {"push", "jmp", "jz", "jnz", "call", "load", "store"};
    const std::set<std::string> grows = {"push", "dup", "over", "load"};
    int n = 0, limit = 0;
    std::cin >> n >> limit;
    std::vector<std::pair<std::string, int64_t>> prog(n);
    for (auto &[op, arg] : prog) {
        std::cin >> op;
        if (withArg.contains(op)) std::cin >> arg;
    }
    std::vector<int64_t> st;
    std::vector<std::pair<int, std::array<int64_t, 8>>> frames(1);
    std::string out;
    int pc = 0, steps = 0;
    while (pc < n) {
        const auto &[op, arg] = prog[pc];
        std::string err;
        auto need = pops.contains(op) ? pops.at(op) : 0;
        if (steps == limit) err = "step limit exceeded";
        else if (st.size() < need) err = "stack underflow";
        else if ((op == "div" || op == "mod") && st.back() == 0) err = "division by zero";
        else if (grows.contains(op) && st.size() == 1000) err = "stack overflow";
        else if (op == "call" && frames.size() == 256) err = "call stack overflow";
        else if (op == "ret" && frames.size() == 1) err = "call stack underflow";
        if (!err.empty()) {
            out += "error: " + err + " at " + std::to_string(pc) + "\n";
            break;
        }
        steps++;
        pc++;
        auto &locals = frames.back().second;
        if (op == "halt") break;
        if (op == "push") st.push_back(arg);
        else if (op == "pop") st.pop_back();
        else if (op == "dup") st.push_back(st.back());
        else if (op == "over") st.push_back(st[st.size() - 2]);
        else if (op == "swap") std::swap(st.back(), st[st.size() - 2]);
        else if (op == "neg") st.back() = static_cast<int64_t>(0 - static_cast<uint64_t>(st.back()));
        else if (op == "not") st.back() = st.back() == 0;
        else if (op == "jmp") pc = static_cast<int>(arg);
        else if (op == "jz" || op == "jnz") {
            if ((st.back() == 0) == (op == "jz")) pc = static_cast<int>(arg);
            st.pop_back();
        } else if (op == "call") {
            frames.push_back({pc, {}});
            pc = static_cast<int>(arg);
        } else if (op == "ret") {
            pc = frames.back().first;
            frames.pop_back();
        } else if (op == "load") st.push_back(locals.at(arg));
        else if (op == "store") {
            locals.at(arg) = st.back();
            st.pop_back();
        } else if (op == "print") {
            out += std::to_string(st.back()) + "\n";
            st.pop_back();
        } else {
            const int64_t a = st.back();
            st.pop_back();
            const auto b = static_cast<uint64_t>(st.back()), ua = static_cast<uint64_t>(a);
            int64_t &r = st.back();
            const int64_t sb = r;
            if (op == "add") r = static_cast<int64_t>(b + ua);
            else if (op == "sub") r = static_cast<int64_t>(b - ua);
            else if (op == "mul") r = static_cast<int64_t>(b * ua);
            // -2^63 / -1 overflows in C++, so dividing by -1 is negation with remainder 0.
            else if (op == "div") r = a == -1 ? static_cast<int64_t>(0 - b) : sb / a;
            else if (op == "mod") r = a == -1 ? 0 : sb % a;
            else if (op == "eq") r = sb == a;
            else if (op == "lt") r = sb < a;
            else r = sb > a;
        }
    }
    out += "stack:";
    for (int64_t x : st) out += " " + std::to_string(x);
    std::cout << out << '\n';
}
