#include <array>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

struct Node {
    std::array<std::unique_ptr<Node>, 26> kids;
    int count = 0;
    bool word = false;
};

static auto root = std::make_unique<Node>();
static long nodes = 1;

static Node *find(const std::string &p) {
    Node *n = root.get();
    for (size_t i = 0; n && i < p.size(); i++) n = n->kids[p[i] - 'a'].get();
    return n;
}

static long size(const Node &n) {
    long s = 1;
    for (const auto &c : n.kids)
        if (c) s += size(*c);
    return s;
}

static void remove(const std::string &p, int k) {
    Node *n = root.get();
    for (char ch : p) {
        n->count -= k;
        auto &c = n->kids[ch - 'a'];
        if (c->count == k) {
            nodes -= size(*c);
            c.reset();
            return;
        }
        n = c.get();
    }
    n->count -= k;
    n->word = false;
}

static void ser(const Node &n, std::string &out) {
    for (int i = 0; i < 26; i++) {
        const Node *c = n.kids[i].get();
        if (!c) continue;
        out += char('a' + i);
        if (c->word) out += '*';
        if (c->count > c->word) {
            out += '(';
            ser(*c, out);
            out += ')';
        }
    }
}

static void list(const Node &n, std::string &s, int &left, std::string &out) {
    if (n.word) {
        out += out.empty() ? s : ' ' + s;
        left--;
    }
    for (int i = 0; i < 26 && left > 0; i++)
        if (n.kids[i]) {
            s.push_back(char('a' + i));
            list(*n.kids[i], s, left, out);
            s.pop_back();
        }
}

int main() {
    std::ios::sync_with_stdio(false);
    std::string line, op, a, b;
    std::getline(std::cin, line);
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        a.clear();
        b.clear();
        in >> op >> a >> b;
        if (op == "insert") {
            Node *f = find(a);
            if (f && f->word) {
                std::cout << "exists\n";
                continue;
            }
            Node *n = root.get();
            for (char ch : a) {
                n->count++;
                auto &c = n->kids[ch - 'a'];
                if (!c) {
                    c = std::make_unique<Node>();
                    nodes++;
                }
                n = c.get();
            }
            n->count++;
            n->word = true;
            std::cout << "added\n";
        } else if (op == "delete") {
            const Node *f = find(a);
            bool ok = f && f->word;
            if (ok) remove(a, 1);
            std::cout << (ok ? "deleted\n" : "missing\n");
        } else if (op == "prune" || op == "count") {
            Node *f = find(a);
            int k = f ? f->count : 0;
            if (op == "prune" && k) {
                if (a.empty()) {
                    root = std::make_unique<Node>();
                    nodes = 1;
                } else {
                    remove(a, k);
                }
            }
            std::cout << k << '\n';
        } else if (op == "list") {
            Node *f = find(b);
            int left = std::stoi(a);
            std::string out;
            if (f) list(*f, b, left, out);
            std::cout << (out.empty() ? "none" : out) << '\n';
        } else if (op == "nodes") {
            std::cout << nodes << '\n';
        } else {
            std::string out = "trie: ";
            ser(*root, out);
            if (out.size() == 6) out.pop_back();
            std::cout << out << '\n';
        }
    }
}
