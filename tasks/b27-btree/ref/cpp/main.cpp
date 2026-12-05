#include <algorithm>
#include <cstddef>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

struct Node {
    std::vector<long long> keys;
    std::vector<std::unique_ptr<Node>> kids;
    bool leaf() const { return kids.empty(); }
    std::ptrdiff_t size() const { return std::ssize(keys); }
    std::ptrdiff_t below(long long k) const { return std::lower_bound(keys.begin(), keys.end(), k) - keys.begin(); }
};

std::ptrdiff_t t = 0;
std::unique_ptr<Node> root = std::make_unique<Node>();

bool find(long long k) {
    for (Node *x = root.get();; ) {
        std::ptrdiff_t i = x->below(k);
        if (i < x->size() && x->keys[i] == k) return true;
        if (x->leaf()) return false;
        x = x->kids[i].get();
    }
}

void split(Node *x, std::ptrdiff_t j) {
    Node *c = x->kids[j].get();
    auto r = std::make_unique<Node>();
    r->keys.assign(c->keys.begin() + t, c->keys.end());
    if (!c->leaf()) {
        std::move(c->kids.begin() + t, c->kids.end(), std::back_inserter(r->kids));
        c->kids.resize(t);
    }
    x->keys.insert(x->keys.begin() + j, c->keys[t - 1]);
    c->keys.resize(t - 1);
    x->kids.insert(x->kids.begin() + j + 1, std::move(r));
}

void insert(long long k) {
    if (root->size() == 2 * t - 1) {
        auto r = std::make_unique<Node>();
        r->kids.push_back(std::move(root));
        root = std::move(r);
        split(root.get(), 0);
    }
    Node *x = root.get();
    while (!x->leaf()) {
        std::ptrdiff_t j = x->below(k);
        if (x->kids[j]->size() == 2 * t - 1) {
            split(x, j);
            if (k > x->keys[j]) j++;
        }
        x = x->kids[j].get();
    }
    x->keys.insert(x->keys.begin() + x->below(k), k);
}

Node *merge(Node *x, std::ptrdiff_t j) {
    Node *a = x->kids[j].get();
    std::unique_ptr<Node> b = std::move(x->kids[j + 1]);
    a->keys.push_back(x->keys[j]);
    a->keys.insert(a->keys.end(), b->keys.begin(), b->keys.end());
    std::move(b->kids.begin(), b->kids.end(), std::back_inserter(a->kids));
    x->keys.erase(x->keys.begin() + j);
    x->kids.erase(x->kids.begin() + j + 1);
    return a;
}

void erase(long long k) {
    Node *x = root.get();
    for (;;) {
        std::ptrdiff_t j = x->below(k);
        if (j < x->size() && x->keys[j] == k) {
            if (x->leaf()) {
                x->keys.erase(x->keys.begin() + j);
                break;
            }
            Node *y = x->kids[j].get(), *z = x->kids[j + 1].get();
            if (y->size() >= t) {
                Node *w = y;
                while (!w->leaf()) w = w->kids.back().get();
                k = x->keys[j] = w->keys.back();
                x = y;
            } else if (z->size() >= t) {
                Node *w = z;
                while (!w->leaf()) w = w->kids.front().get();
                k = x->keys[j] = w->keys.front();
                x = z;
            } else {
                x = merge(x, j);
            }
            continue;
        }
        Node *c = x->kids[j].get();
        if (c->size() == t - 1) {
            Node *l = j > 0 ? x->kids[j - 1].get() : nullptr;
            Node *r = j < x->size() ? x->kids[j + 1].get() : nullptr;
            if (l && l->size() >= t) {
                c->keys.insert(c->keys.begin(), x->keys[j - 1]);
                x->keys[j - 1] = l->keys.back();
                l->keys.pop_back();
                if (!l->leaf()) {
                    c->kids.insert(c->kids.begin(), std::move(l->kids.back()));
                    l->kids.pop_back();
                }
            } else if (r && r->size() >= t) {
                c->keys.push_back(x->keys[j]);
                x->keys[j] = r->keys.front();
                r->keys.erase(r->keys.begin());
                if (!r->leaf()) {
                    c->kids.push_back(std::move(r->kids.front()));
                    r->kids.erase(r->kids.begin());
                }
            } else {
                c = merge(x, r ? j : j - 1);
            }
        }
        x = c;
    }
    if (root->keys.empty() && !root->leaf()) root = std::move(root->kids[0]);
}

int main() {
    std::ios::sync_with_stdio(false);
    int q = 0;
    std::string op;
    long long k = 0;
    std::cin >> t >> q;
    while (q-- > 0 && std::cin >> op) {
        if (op == "dump") {
            std::vector<const Node *> st{root.get()};
            for (bool first = true; !st.empty(); first = false) {
                const Node *x = st.back();
                st.pop_back();
                std::cout << (first ? "[" : " [");
                for (size_t i = 0; i < x->keys.size(); i++) std::cout << (i ? " " : "") << x->keys[i];
                std::cout << ']';
                for (auto it = x->kids.rbegin(); it != x->kids.rend(); ++it) st.push_back(it->get());
            }
            std::cout << '\n';
            continue;
        }
        std::cin >> k;
        if (op == "find") std::cout << (find(k) ? "yes\n" : "no\n");
        else if (op == "insert" && !find(k)) insert(k);
        else if (op == "delete" && find(k)) erase(k);
    }
}
