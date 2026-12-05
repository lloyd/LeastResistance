#include <iostream>
#include <iterator>
#include <string>
#include <vector>

struct Fail {
    size_t at;
    std::string msg;
};

static void encode(const std::string &f, bool alone, std::string &out) {
    if ((alone && f.empty()) || f.find_first_of(",\"\r\n") != std::string::npos) {
        out += '"';
        for (char c : f) out += c == '"' ? "\"\"" : std::string(1, c);
        out += '"';
    } else {
        out += f;
    }
}

static std::string parse(const std::string &s) {
    std::string out;
    size_t i = 0, width = 0;
    while (i < s.size()) {
        size_t start = i;
        std::vector<std::string> fields;
        for (;;) {
            std::string field;
            if (s[i] == '"') {
                size_t q = i++;
                for (;;) {
                    size_t j = s.find('"', i);
                    if (j == std::string::npos) throw Fail{q, "unterminated quoted field"};
                    field.append(s, i, j - i);
                    i = j + 1;
                    if (i == s.size() || s[i] != '"') break;
                    field += '"';
                    i++;
                }
                if (s.compare(i, 1, ",") != 0 && s.compare(i, 1, "\n") != 0 && s.compare(i, 2, "\r\n") != 0)
                    throw Fail{i, "expected comma or line break after closing quote"};
            } else {
                size_t j = s.find_first_of(",\n\r\"", i);
                if (s[j] == '"') throw Fail{j, "quote in unquoted field"};
                if (s[j] == '\r' && s.compare(j + 1, 1, "\n") != 0) throw Fail{j, "bare CR"};
                field = s.substr(i, j - i);
                i = j;
            }
            fields.push_back(std::move(field));
            if (s[i++] != ',') {
                if (s[i - 1] == '\r') i++;
                break;
            }
        }
        if (width == 0) width = fields.size();
        if (fields.size() != width)
            throw Fail{start, "expected " + std::to_string(width) + " fields, found " + std::to_string(fields.size())};
        for (size_t k = 0; k < fields.size(); k++) {
            if (k > 0) out += ',';
            encode(fields[k], fields.size() == 1, out);
        }
        out += '\n';
    }
    return out;
}

int main() {
    std::string s(std::istreambuf_iterator<char>(std::cin), {});
    try {
        std::cout << parse(s);
    } catch (const Fail &e) {
        size_t line = 1, last = 0;
        for (size_t k = 0; k < e.at; k++)
            if (s[k] == '\n') line++, last = k + 1;
        std::cout << "error at line " << line << ", column " << e.at - last + 1 << ": " << e.msg << '\n';
    }
}
