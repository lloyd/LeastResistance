#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using Word = std::int64_t;
using UWord = std::uint64_t;

constexpr int kWordBits = std::numeric_limits<UWord>::digits;
constexpr std::size_t kMemorySize = 256;
constexpr std::size_t kStackLimit = 256;
constexpr std::size_t kCallLimit = 64;
constexpr long kStepLimit = 100000;

enum class Op {
    Push, Pop, Dup, Swap, Over, Rot,
    Add, Sub, Mul, Div, Mod, Neg,
    And, Or, Xor, Not, Shl, Shr, Sar,
    Eq, Ne, Lt, Le, Ltu,
    Divu, Modu, Addv, Subv, Mulv,
    Jmp, Jz, Jnz, Call, Ret,
    Load, Store, Ld, St,
    Print, Printx, Printu, Halt,
};

struct OpInfo {
    Op op;
    int pops;
    bool grows;
    bool operand;
    bool binary;
};

const std::unordered_map<std::string_view, OpInfo> kOps = {
    {"push", {Op::Push, 0, true, true, false}},
    {"pop", {Op::Pop, 1, false, false, false}},
    {"dup", {Op::Dup, 1, true, false, false}},
    {"swap", {Op::Swap, 2, false, false, false}},
    {"over", {Op::Over, 2, true, false, false}},
    {"rot", {Op::Rot, 3, false, false, false}},
    {"add", {Op::Add, 2, false, false, true}},
    {"sub", {Op::Sub, 2, false, false, true}},
    {"mul", {Op::Mul, 2, false, false, true}},
    {"div", {Op::Div, 2, false, false, true}},
    {"mod", {Op::Mod, 2, false, false, true}},
    {"neg", {Op::Neg, 1, false, false, false}},
    {"and", {Op::And, 2, false, false, true}},
    {"or", {Op::Or, 2, false, false, true}},
    {"xor", {Op::Xor, 2, false, false, true}},
    {"not", {Op::Not, 1, false, false, false}},
    {"shl", {Op::Shl, 2, false, false, true}},
    {"shr", {Op::Shr, 2, false, false, true}},
    {"sar", {Op::Sar, 2, false, false, true}},
    {"eq", {Op::Eq, 2, false, false, true}},
    {"ne", {Op::Ne, 2, false, false, true}},
    {"lt", {Op::Lt, 2, false, false, true}},
    {"le", {Op::Le, 2, false, false, true}},
    {"ltu", {Op::Ltu, 2, false, false, true}},
    {"divu", {Op::Divu, 2, false, false, true}},
    {"modu", {Op::Modu, 2, false, false, true}},
    {"addv", {Op::Addv, 2, false, false, true}},
    {"subv", {Op::Subv, 2, false, false, true}},
    {"mulv", {Op::Mulv, 2, false, false, true}},
    {"jmp", {Op::Jmp, 0, false, true, false}},
    {"jz", {Op::Jz, 1, false, true, false}},
    {"jnz", {Op::Jnz, 1, false, true, false}},
    {"call", {Op::Call, 0, false, true, false}},
    {"ret", {Op::Ret, 0, false, false, false}},
    {"load", {Op::Load, 1, false, false, false}},
    {"store", {Op::Store, 2, false, false, false}},
    {"ld", {Op::Ld, 0, true, true, false}},
    {"st", {Op::St, 1, false, true, false}},
    {"print", {Op::Print, 1, false, false, false}},
    {"printx", {Op::Printx, 1, false, false, false}},
    {"printu", {Op::Printu, 1, false, false, false}},
    {"halt", {Op::Halt, 0, false, false, false}},
};

class AsmError : public std::runtime_error {
public:
    AsmError(int line, const std::string& msg) : std::runtime_error(msg), line_(line) {}
    int line() const { return line_; }

private:
    int line_;
};

// A value known at once, or a name resolved after every line has been read.
struct Operand {
    Word value = 0;
    std::string name;
    int line = 0;
};

struct Instr {
    OpInfo info;
    Operand arg;
};

struct DataBlock {
    std::size_t addr;
    std::vector<Operand> values;
};

bool isName(std::string_view s) {
    if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    return std::all_of(s.begin(), s.end(),
                       [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

bool allOf(std::string_view s, int (*pred)(int)) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [pred](char c) { return pred(static_cast<unsigned char>(c)); });
}

bool isDecimal(std::string_view s) {
    if (!s.empty() && s[0] == '-') s.remove_prefix(1);
    return allOf(s, isdigit);
}

template <typename T>
std::optional<T> parseNumber(std::string_view s, int base) {
    T v{};
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v, base);
    if (ec != std::errc() || end != s.data() + s.size()) return std::nullopt;
    return v;
}

// Returns nullopt when the text is not a literal at all.
std::optional<Word> parseLiteral(std::string_view text, int line) {
    if (isDecimal(text)) {
        auto v = parseNumber<Word>(text, 10);
        if (!v) throw AsmError(line, "operand out of range");
        return v;
    }
    if (text.substr(0, 2) == "0x" && allOf(text.substr(2), isxdigit)) {
        auto v = parseNumber<UWord>(text.substr(2), 16);
        if (!v) throw AsmError(line, "operand out of range");
        return static_cast<Word>(*v);
    }
    if (text.size() == 3 && text[0] == '\'' && text[2] == '\'') return static_cast<Word>(static_cast<unsigned char>(text[1]));
    return std::nullopt;
}

Operand parseOperand(std::string_view text, int line) {
    if (auto v = parseLiteral(text, line)) return Operand{*v, "", line};
    if (isName(text)) return Operand{0, std::string(text), line};
    throw AsmError(line, "bad operand " + std::string(text));
}

class Assembler {
public:
    std::vector<Instr> code;
    std::vector<DataBlock> data;

    void assemble(const std::string& source) {
        std::istringstream in(source);
        std::string text;
        int line = 0;
        while (std::getline(in, text)) assembleLine(text, ++line);
        std::vector<Operand*> pending;
        for (auto& ins : code)
            if (ins.info.operand) pending.push_back(&ins.arg);
        for (auto& block : data)
            for (auto& v : block.values) pending.push_back(&v);
        std::stable_sort(pending.begin(), pending.end(), [](auto* a, auto* b) { return a->line < b->line; });
        for (Operand* o : pending) {
            if (o->name.empty()) continue;
            auto it = names_.find(o->name);
            if (it == names_.end()) throw AsmError(o->line, "undefined name " + o->name);
            o->value = it->second;
        }
    }

private:
    std::unordered_map<std::string, Word> names_;

    void define(const std::string& name, Word value, int line) {
        if (!names_.emplace(name, value).second) throw AsmError(line, "duplicate name " + name);
    }

    void directive(const std::vector<std::string>& tok, int line) {
        if (tok[0] == ".const") {
            if (tok.size() < 3) throw AsmError(line, "missing operand");
            if (tok.size() > 3) throw AsmError(line, "too many operands");
            if (!isName(tok[1])) throw AsmError(line, "bad name " + tok[1]);
            auto v = parseLiteral(tok[2], line);
            if (!v) throw AsmError(line, "bad operand " + tok[2]);
            define(tok[1], *v, line);
        } else if (tok[0] == ".data") {
            if (tok.size() < 3) throw AsmError(line, "missing operand");
            auto addr = isDecimal(tok[1]) ? parseNumber<long long>(tok[1], 10) : std::nullopt;
            if (!addr || *addr < 0 || *addr >= static_cast<long long>(kMemorySize)) throw AsmError(line, "bad address");
            DataBlock block{static_cast<std::size_t>(*addr), {}};
            for (std::size_t i = 2; i < tok.size(); ++i) block.values.push_back(parseOperand(tok[i], line));
            if (block.addr + block.values.size() > kMemorySize) throw AsmError(line, "data out of range");
            data.push_back(std::move(block));
        } else {
            throw AsmError(line, "unknown directive " + tok[0]);
        }
    }

    void statement(const std::vector<std::string>& tok, int line) {
        auto it = kOps.find(tok[0]);
        if (it == kOps.end()) throw AsmError(line, "unknown instruction " + tok[0]);
        const OpInfo& info = it->second;
        if (tok.size() > 2) throw AsmError(line, "too many operands");
        if (info.operand && tok.size() < 2) throw AsmError(line, "missing operand");
        if (!info.operand && tok.size() > 1) throw AsmError(line, "unexpected operand");
        code.push_back({info, info.operand ? parseOperand(tok[1], line) : Operand{0, "", line}});
    }

    void assembleLine(std::string text, int line) {
        text = text.substr(0, text.find(';'));
        std::istringstream words(text);
        std::vector<std::string> tok{std::istream_iterator<std::string>(words), std::istream_iterator<std::string>()};
        if (!tok.empty() && tok[0].back() == ':') {
            std::string label = tok[0].substr(0, tok[0].size() - 1);
            if (!isName(label)) throw AsmError(line, "bad label " + tok[0]);
            define(label, static_cast<Word>(code.size()), line);
            tok.erase(tok.begin());
        }
        if (tok.empty()) return;
        if (tok[0][0] == '.')
            directive(tok, line);
        else
            statement(tok, line);
    }
};

std::string hexWord(Word v) {
    std::ostringstream s;
    s << std::hex << std::setw(kWordBits / 4) << std::setfill('0') << static_cast<UWord>(v);
    return s.str();
}

bool isChecked(Op op) { return op == Op::Addv || op == Op::Subv || op == Op::Mulv; }

// b op a for the checked instructions, or nullopt when the exact result is not a word.
std::optional<Word> checked(Op op, Word b, Word a) {
    Word r = 0;
    bool overflow = false;
    switch (op) {
    case Op::Addv: overflow = __builtin_add_overflow(b, a, &r); break;
    case Op::Subv: overflow = __builtin_sub_overflow(b, a, &r); break;
    case Op::Mulv: overflow = __builtin_mul_overflow(b, a, &r); break;
    default: throw std::logic_error("not a checked instruction");
    }
    if (overflow) return std::nullopt;
    return r;
}

Word binary(Op op, Word b, Word a) {
    const unsigned shift = static_cast<UWord>(a) & (kWordBits - 1);
    const auto ub = static_cast<UWord>(b), ua = static_cast<UWord>(a);
    switch (op) {
    case Op::Add: return static_cast<Word>(ub + ua);
    case Op::Sub: return static_cast<Word>(ub - ua);
    case Op::Mul: return static_cast<Word>(ub * ua);
    // The most negative word divided by -1 overflows in C++, so -1 is negation.
    case Op::Div: return a == -1 ? static_cast<Word>(UWord{0} - ub) : b / a;
    case Op::Mod: return a == -1 ? 0 : b % a;
    case Op::And: return b & a;
    case Op::Or: return b | a;
    case Op::Xor: return b ^ a;
    case Op::Shl: return static_cast<Word>(ub << shift);
    case Op::Shr: return static_cast<Word>(ub >> shift);
    case Op::Sar: return b >> shift;
    case Op::Eq: return b == a;
    case Op::Ne: return b != a;
    case Op::Lt: return b < a;
    case Op::Le: return b <= a;
    case Op::Ltu: return ub < ua;
    case Op::Divu: return static_cast<Word>(ub / ua);
    case Op::Modu: return static_cast<Word>(ub % ua);
    case Op::Addv:
    case Op::Subv:
    case Op::Mulv: return checked(op, b, a).value_or(0);
    default: throw std::logic_error("not a binary instruction");
    }
}

class Machine {
public:
    Machine(std::vector<Instr> code, const std::vector<DataBlock>& data) : code_(std::move(code)) {
        memory_.fill(0);
        for (const auto& block : data)
            for (std::size_t i = 0; i < block.values.size(); ++i) memory_[block.addr + i] = block.values[i].value;
    }

    void run() {
        while (pc_ < code_.size()) {
            const Instr& ins = code_[pc_];
            if (const char* err = check(ins)) {
                output_.push_back("error: " + std::string(err) + " at " + std::to_string(pc_));
                return;
            }
            ++steps_;
            ++pc_;
            execute(ins);
        }
    }

    void report(std::ostream& out) const {
        for (const auto& line : output_) out << line << '\n';
        out << "steps: " << steps_ << "\nstack:";
        for (Word v : stack_) out << ' ' << v;
        out << "\nmemory:";
        for (std::size_t i = 0; i < kMemorySize; ++i)
            if (memory_[i] != 0) out << ' ' << i << ':' << memory_[i];
        out << '\n';
    }

private:
    std::vector<Instr> code_;
    std::array<Word, kMemorySize> memory_{};
    std::vector<Word> stack_;
    std::vector<std::size_t> calls_;
    std::size_t pc_ = 0;
    long steps_ = 0;
    std::vector<std::string> output_;

    static bool validAddress(Word v) { return v >= 0 && static_cast<std::size_t>(v) < kMemorySize; }

    Word top() const { return stack_.back(); }

    Word pop() {
        Word v = stack_.back();
        stack_.pop_back();
        return v;
    }

    bool jumps(Op op) const {
        switch (op) {
        case Op::Jmp:
        case Op::Call: return true;
        case Op::Jz: return top() == 0;
        case Op::Jnz: return top() != 0;
        default: return false;
        }
    }

    // The error the instruction would fail with, or nullptr; nothing changes yet.
    const char* check(const Instr& ins) const {
        const Op op = ins.info.op;
        const Word arg = ins.arg.value;
        if (steps_ == kStepLimit) return "step limit exceeded";
        if (stack_.size() < static_cast<std::size_t>(ins.info.pops)) return "stack underflow";
        if ((op == Op::Div || op == Op::Mod || op == Op::Divu || op == Op::Modu) && top() == 0) return "division by zero";
        if ((op == Op::Load || op == Op::Store) && !validAddress(top())) return "bad address";
        if ((op == Op::Ld || op == Op::St) && !validAddress(arg)) return "bad address";
        if (ins.info.grows && stack_.size() == kStackLimit) return "stack overflow";
        if (jumps(op) && (arg < 0 || static_cast<std::size_t>(arg) > code_.size())) return "bad jump";
        if (op == Op::Call && calls_.size() == kCallLimit) return "call stack overflow";
        if (op == Op::Ret && calls_.empty()) return "return without call";
        if (isChecked(op) && !checked(op, stack_[stack_.size() - 2], top())) return "overflow";
        return nullptr;
    }

    void execute(const Instr& ins) {
        const Word arg = ins.arg.value;
        if (ins.info.binary) {
            Word a = pop();
            Word b = pop();
            stack_.push_back(binary(ins.info.op, b, a));
            return;
        }
        const std::size_t n = stack_.size();
        switch (ins.info.op) {
        case Op::Push: stack_.push_back(arg); break;
        case Op::Pop: stack_.pop_back(); break;
        case Op::Dup: stack_.push_back(top()); break;
        case Op::Swap: std::swap(stack_[n - 1], stack_[n - 2]); break;
        case Op::Over: stack_.push_back(stack_[n - 2]); break;
        case Op::Rot: std::rotate(stack_.end() - 3, stack_.end() - 2, stack_.end()); break;
        case Op::Neg: stack_[n - 1] = static_cast<Word>(UWord{0} - static_cast<UWord>(stack_[n - 1])); break;
        case Op::Not: stack_[n - 1] = ~stack_[n - 1]; break;
        case Op::Jmp: pc_ = static_cast<std::size_t>(arg); break;
        case Op::Jz:
            if (pop() == 0) pc_ = static_cast<std::size_t>(arg);
            break;
        case Op::Jnz:
            if (pop() != 0) pc_ = static_cast<std::size_t>(arg);
            break;
        case Op::Call:
            calls_.push_back(pc_);
            pc_ = static_cast<std::size_t>(arg);
            break;
        case Op::Ret:
            pc_ = calls_.back();
            calls_.pop_back();
            break;
        case Op::Load: stack_[n - 1] = memory_[static_cast<std::size_t>(stack_[n - 1])]; break;
        case Op::Store: {
            auto addr = static_cast<std::size_t>(pop());
            memory_[addr] = pop();
            break;
        }
        case Op::Ld: stack_.push_back(memory_[static_cast<std::size_t>(arg)]); break;
        case Op::St: memory_[static_cast<std::size_t>(arg)] = pop(); break;
        case Op::Print: output_.push_back(std::to_string(pop())); break;
        case Op::Printx: output_.push_back(hexWord(pop())); break;
        case Op::Printu: output_.push_back(std::to_string(static_cast<UWord>(pop()))); break;
        case Op::Halt: pc_ = code_.size(); break;
        default: throw std::logic_error("unhandled instruction");
        }
    }
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::string source{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};
    try {
        Assembler as;
        as.assemble(source);
        Machine machine(std::move(as.code), as.data);
        machine.run();
        machine.report(std::cout);
    } catch (const AsmError& e) {
        std::cout << "asm error at line " << e.line() << ": " << e.what() << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
