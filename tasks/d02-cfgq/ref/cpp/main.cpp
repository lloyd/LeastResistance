#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

class ParseError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

class QueryError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

constexpr std::string_view kWs = " \t";

std::string_view trim(std::string_view s) {
    const auto b = s.find_first_not_of(kWs);
    if (b == std::string_view::npos) return {};
    return s.substr(b, s.find_last_not_of(kWs) - b + 1);
}

bool isName(std::string_view s) {
    if (s.empty() || s[0] < 'a' || s[0] > 'z') return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

// Literal text, or a ${...} reference when isRef; an empty section names a key
// of the section the value is expanded for.
struct Part {
    bool isRef = false;
    std::string text;
    std::string section;
    std::string key;
};

enum class Kind { Int, Bool, String, List };

struct Value {
    Kind kind = Kind::String;
    std::int64_t num = 0;
    bool flag = false;
    std::vector<Part> parts;
    std::vector<Value> items;

    const char* typeName() const {
        switch (kind) {
        case Kind::Int: return "int";
        case Kind::Bool: return "bool";
        case Kind::String: return "string";
        case Kind::List: return "list";
        }
        return "";
    }
};

std::vector<Part> parseParts(std::string_view text, bool escapes) {
    std::vector<Part> parts;
    std::string buf;
    auto flush = [&] {
        if (!buf.empty()) parts.push_back(Part{false, std::exchange(buf, {}), "", ""});
    };
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (escapes && c == '\\') {
            const char e = i + 1 < text.size() ? text[i + 1] : '\0';
            if (e == 't') buf += '\t';
            else if (e == '"' || e == '\\' || e == '$') buf += e;
            else throw ParseError("bad escape");
            i += 2;
        } else if (text.substr(i, 2) == "${") {
            const auto end = text.find('}', i);
            if (end == std::string_view::npos) throw ParseError("bad reference");
            const auto inner = text.substr(i + 2, end - i - 2);
            const auto dot = inner.find('.');
            Part ref{true, "", "", std::string(inner)};
            if (!isName(inner)) {
                if (dot == std::string_view::npos || !isName(inner.substr(0, dot)) || !isName(inner.substr(dot + 1)))
                    throw ParseError("bad reference");
                ref.section = std::string(inner.substr(0, dot));
                ref.key = std::string(inner.substr(dot + 1));
            }
            flush();
            parts.push_back(std::move(ref));
            i = end + 1;
        } else {
            buf += c;
            ++i;
        }
    }
    flush();
    return parts;
}

// The index of the quote closing the string that opens at text[start].
std::size_t scanQuoted(std::string_view text, std::size_t start) {
    for (std::size_t i = start + 1; i < text.size(); ++i) {
        if (text[i] == '\\') ++i;
        else if (text[i] == '"') return i;
    }
    throw ParseError("unterminated string");
}

std::optional<Value> parseScalar(std::string_view text) {
    Value v;
    if (text == "true" || text == "false") {
        v.kind = Kind::Bool;
        v.flag = text == "true";
        return v;
    }
    auto digits = text;
    if (!digits.empty() && digits[0] == '-') digits.remove_prefix(1);
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string_view::npos) return std::nullopt;
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), v.num);
    if (ec != std::errc() || ptr != text.data() + text.size()) throw ParseError("integer out of range");
    v.kind = Kind::Int;
    return v;
}

std::size_t skipWs(std::string_view s, std::size_t i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return i;
}

Value parseList(std::string_view text) {
    Value list;
    list.kind = Kind::List;
    std::size_t i = 1;
    for (;;) {
        i = skipWs(text, i);
        if (list.items.empty() && i < text.size() && text[i] == ']') {
            ++i;
            break;
        }
        if (i < text.size() && text[i] == '"') {
            const auto close = scanQuoted(text, i);
            Value item;
            item.parts = parseParts(text.substr(i + 1, close - i - 1), true);
            list.items.push_back(std::move(item));
            i = close + 1;
        } else {
            auto end = text.find_first_of(",]", i);
            if (end == std::string_view::npos) end = text.size();
            auto item = parseScalar(trim(text.substr(i, end - i)));
            if (!item) throw ParseError("bad list");
            list.items.push_back(std::move(*item));
            i = end;
        }
        i = skipWs(text, i);
        if (i < text.size() && text[i] == ',') {
            ++i;
            continue;
        }
        if (i < text.size() && text[i] == ']') {
            ++i;
            break;
        }
        throw ParseError("bad list");
    }
    if (!trim(text.substr(i)).empty()) throw ParseError("bad list");
    return list;
}

Value parseValue(std::string_view text) {
    if (text.empty()) throw ParseError("missing value");
    if (auto v = parseScalar(text)) return *v;
    if (text[0] == '"') {
        const auto close = scanQuoted(text, 0);
        if (!trim(text.substr(close + 1)).empty()) throw ParseError("trailing text");
        Value v;
        v.parts = parseParts(text.substr(1, close - 1), true);
        return v;
    }
    if (text[0] == '[') return parseList(text);
    Value v;
    v.parts = parseParts(text, false);
    return v;
}

struct Section {
    std::string name;
    std::vector<const Section*> parents;
    std::map<std::string, Value> entries;
};

class Config {
public:
    void parse(const std::vector<std::string>& lines) {
        Section* current = nullptr;
        for (std::size_t n = 0; n < lines.size(); ++n) {
            const auto line = trim(lines[n]);
            try {
                if (line.empty() || line[0] == '#' || line[0] == ';') continue;
                if (line[0] == '[') current = &header(line);
                else entry(current, line);
            } catch (const ParseError& e) {
                throw ParseError("line " + std::to_string(n + 1) + ": " + e.what());
            }
        }
    }

    const std::vector<std::string>& order() const { return order_; }

    Section& section(const std::string& name) {
        auto it = sections_.find(name);
        if (it == sections_.end()) throw QueryError("no section " + name);
        return *it->second;
    }

    Section* find(const std::string& name) {
        auto it = sections_.find(name);
        return it == sections_.end() ? nullptr : it->second.get();
    }

    // The section, then each parent's lineage in turn, each section once.
    static std::vector<const Section*> lineage(const Section& s) {
        std::vector<const Section*> order;
        std::function<void(const Section*)> visit = [&](const Section* x) {
            if (std::find(order.begin(), order.end(), x) != order.end()) return;
            order.push_back(x);
            for (const Section* p : x->parents) visit(p);
        };
        visit(&s);
        return order;
    }

    // The section of s's lineage that holds key, or nullptr.
    static const Section* owner(const Section& s, const std::string& key) {
        for (const Section* x : lineage(s))
            if (x->entries.count(key)) return x;
        return nullptr;
    }

    // The value of key as seen from s, or nullptr.
    const Value* lookup(const Section& s, const std::string& key) const {
        const Section* o = owner(s, key);
        return o ? &o->entries.at(key) : nullptr;
    }

    std::vector<std::string> keys(const Section& s) const {
        std::vector<std::string> out;
        for (const Section* x : lineage(s))
            for (const auto& [k, v] : x->entries) out.push_back(k);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    const Value& value(const std::string& sec, const std::string& key) {
        const Value* v = lookup(section(sec), key);
        if (!v) throw QueryError("no key " + sec + "." + key);
        return *v;
    }

    static void store(Section& s, const std::string& key, Value v) { s.entries[key] = std::move(v); }

private:
    std::vector<std::string> order_;
    std::unordered_map<std::string, std::unique_ptr<Section>> sections_;

    Section& header(std::string_view line) {
        if (line.back() != ']') throw ParseError("bad section header");
        const auto inner = line.substr(1, line.size() - 2);
        const auto colon = inner.find(':');
        const std::string name(trim(inner.substr(0, colon)));
        std::vector<std::string> parents;
        if (colon != std::string_view::npos) {
            auto list = inner.substr(colon + 1);
            for (;;) {
                const auto comma = list.find(',');
                parents.emplace_back(trim(list.substr(0, comma)));
                if (!isName(parents.back())) throw ParseError("bad section header");
                if (comma == std::string_view::npos) break;
                list.remove_prefix(comma + 1);
            }
        }
        if (!isName(name)) throw ParseError("bad section header");
        const bool exists = sections_.count(name) > 0;
        if (exists && colon != std::string_view::npos) throw ParseError("parents redeclared");
        std::vector<const Section*> resolved;
        for (std::size_t i = 0; i < parents.size(); ++i) {
            if (std::find(parents.begin(), parents.begin() + static_cast<std::ptrdiff_t>(i), parents[i]) !=
                parents.begin() + static_cast<std::ptrdiff_t>(i))
                throw ParseError("duplicate parent " + parents[i]);
            const Section* p = find(parents[i]);
            if (!p) throw ParseError("unknown parent " + parents[i]);
            resolved.push_back(p);
        }
        auto& slot = sections_[name];
        if (!exists) {
            slot = std::make_unique<Section>(Section{name, std::move(resolved), {}});
            order_.push_back(name);
        }
        return *slot;
    }

    void entry(Section* current, std::string_view line) {
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) throw ParseError("missing =");
        const std::string key(trim(line.substr(0, eq)));
        if (!isName(key)) throw ParseError("bad key");
        if (!current) throw ParseError("key outside section");
        Value v = parseValue(trim(line.substr(eq + 1)));
        if (current->entries.count(key)) throw ParseError("duplicate key " + key);
        store(*current, key, std::move(v));
    }
};

// Expands references; active holds the section.key pairs being expanded, so
// a reference back into one of them is a cycle. A bare reference resolves in
// the section the value is expanded for, which for an inherited value is not
// the one holding it.
class Expander {
public:
    Expander(Config& config, const std::string& sec, const std::string& key) : config_(config), active_{sec + "." + key} {}

    std::string display(const Value& v, const std::string& context, bool quote) {
        switch (v.kind) {
        case Kind::Int: return std::to_string(v.num);
        case Kind::Bool: return v.flag ? "true" : "false";
        case Kind::String: {
            std::string out;
            for (const auto& p : v.parts) out += p.isRef ? resolve(p, context) : p.text;
            return quote ? "\"" + out + "\"" : out;
        }
        case Kind::List: {
            std::string out = "[";
            for (std::size_t i = 0; i < v.items.size(); ++i) out += (i ? ", " : "") + display(v.items[i], context, true);
            return out + "]";
        }
        }
        return {};
    }

private:
    Config& config_;
    std::vector<std::string> active_;

    std::string resolve(const Part& p, const std::string& context) {
        const std::string sec = p.section.empty() ? context : p.section;
        const Section* s = config_.find(sec);
        const Value* v = s ? config_.lookup(*s, p.key) : nullptr;
        const std::string pair = sec + "." + p.key;
        if (!v) throw QueryError("undefined reference " + pair);
        if (std::find(active_.begin(), active_.end(), pair) != active_.end())
            throw QueryError("reference cycle at " + pair);
        active_.push_back(pair);
        std::string text = display(*v, sec, false);
        active_.pop_back();
        return text;
    }
};

std::string expand(Config& config, const std::string& sec, const std::string& key, const Value& v) {
    return Expander(config, sec, key).display(v, sec, false);
}

std::pair<std::string, std::string> splitPath(const std::string& path) {
    const auto dot = path.find('.');
    if (dot == std::string::npos || !isName(path.substr(0, dot)) || !isName(path.substr(dot + 1)))
        throw QueryError("bad query");
    return {path.substr(0, dot), path.substr(dot + 1)};
}

std::string joinOrNone(const std::vector<std::string>& words) {
    if (words.empty()) return "(none)";
    std::string out;
    for (const auto& w : words) out += (out.empty() ? "" : " ") + w;
    return out;
}

std::string sum(const Value& v) {
    if (v.kind == Kind::Int) return std::to_string(v.num);
    if (v.kind != Kind::List || std::any_of(v.items.begin(), v.items.end(), [](const Value& i) { return i.kind != Kind::Int; }))
        throw QueryError("not numeric");
    std::int64_t total = 0;
    for (const auto& item : v.items)
        if (__builtin_add_overflow(total, item.num, &total)) throw QueryError("overflow");
    return std::to_string(total);
}

std::vector<std::string> setQuery(Config& config, std::string_view line) {
    auto rest = trim(line.substr(3));
    const auto cut = rest.find_first_of(kWs);
    if (cut == std::string_view::npos) throw QueryError("bad query");
    auto [sec, key] = splitPath(std::string(rest.substr(0, cut)));
    Section& s = config.section(sec);
    try {
        Config::store(s, key, parseValue(trim(rest.substr(cut))));
    } catch (const ParseError& e) {
        throw QueryError(e.what());
    }
    return {"ok"};
}

std::vector<std::string> query(Config& config, const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> w{std::istream_iterator<std::string>(in), std::istream_iterator<std::string>()};
    if (w[0] == "set") return setQuery(config, trim(line));
    static const std::map<std::string, std::size_t> arity = {
        {"sections", 0}, {"keys", 1}, {"get", 1}, {"type", 1}, {"has", 1},
        {"len", 1}, {"sum", 1}, {"dump", 1}, {"unset", 1}, {"origin", 1}, {"lineage", 1},
    };
    auto it = arity.find(w[0]);
    if (it == arity.end() || w.size() != it->second + 1) throw QueryError("bad query");
    const std::string& cmd = w[0];
    if (cmd == "sections") return {joinOrNone(config.order())};
    if (cmd == "keys") return {joinOrNone(config.keys(config.section(w[1])))};
    if (cmd == "lineage") {
        std::vector<std::string> names;
        for (const Section* s : Config::lineage(config.section(w[1]))) names.push_back(s->name);
        return {joinOrNone(names)};
    }
    if (cmd == "dump") {
        Section& s = config.section(w[1]);
        std::vector<std::string> out{"[" + s.name + "]"};
        for (const auto& k : config.keys(s)) {
            try {
                out.push_back(k + " = " + expand(config, s.name, k, *config.lookup(s, k)));
            } catch (const QueryError& e) {
                out.push_back(k + " ! " + e.what());
            }
        }
        return out;
    }
    auto [sec, key] = splitPath(w[1]);
    if (cmd == "has") return {config.lookup(config.section(sec), key) ? "true" : "false"};
    if (cmd == "unset") {
        if (config.section(sec).entries.erase(key) == 0) throw QueryError("no key " + sec + "." + key);
        return {"ok"};
    }
    const Value& v = config.value(sec, key);
    if (cmd == "type") return {v.typeName()};
    if (cmd == "origin") return {Config::owner(config.section(sec), key)->name};
    if (cmd == "get") return {expand(config, sec, key, v)};
    if (cmd == "sum") return {sum(v)};
    if (v.kind == Kind::List) return {std::to_string(v.items.size())};
    if (v.kind == Kind::String) return {std::to_string(expand(config, sec, key, v).size())};
    throw QueryError("no length");
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);) lines.push_back(line);
    std::size_t split = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (trim(lines[i]) == "%%") {
            split = i;
            break;
        }
    }
    Config config;
    try {
        config.parse(std::vector<std::string>(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(split)));
    } catch (const ParseError& e) {
        std::cout << "error: " << e.what() << '\n';
        return 0;
    }
    for (std::size_t i = split + 1; i < lines.size(); ++i) {
        if (trim(lines[i]).empty()) continue;
        try {
            for (const auto& out : query(config, lines[i])) std::cout << out << '\n';
        } catch (const QueryError& e) {
            std::cout << "error: " << e.what() << '\n';
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
    return 0;
}
