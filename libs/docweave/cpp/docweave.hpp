// docweave: named documents built as trees of nodes. See docweave.md.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace docweave {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct Invalid : Error {
    using Error::Error;
};
struct NotFound : Error {
    using Error::Error;
};
struct Conflict : Error {
    using Error::Error;
};
struct Nesting : Error {
    using Error::Error;
};
struct Broken : Error {
    using Error::Error;
};
struct Busy : Error {
    using Error::Error;
};

// One node met by a walk.
struct Step {
    std::int64_t id;
    std::int64_t depth;
    std::string kind;
};

namespace detail {

inline constexpr std::size_t kMaxAttrs = 8;

struct Node {
    std::int64_t id = 0, parent = 0;
    std::string kind, text, style = "plain";
    bool ordered = false;
    std::int64_t columns = 0;
    std::map<std::string, std::string> attrs;
    std::vector<std::int64_t> kids;
};

inline bool holds(const std::string &parent, const std::string &kind) {
    if (parent == "root" || parent == "section") return kind == "section" || kind == "para" || kind == "list" || kind == "table";
    if (parent == "list") return kind == "item";
    if (parent == "table") return kind == "row";
    if (parent == "row") return kind == "cell";
    if (parent == "para" || parent == "item" || parent == "cell") return kind == "span";
    return false;
}

inline std::string wrap(const std::string &style) {
    if (style == "bold") return "*";
    if (style == "italic") return "_";
    if (style == "code") return "`";
    return "";
}

struct Doc {
    std::map<std::int64_t, Node> nodes;
    std::int64_t root = 0, next = 1;

    Node &at(std::int64_t id) { return nodes.at(id); }
    const Node &at(std::int64_t id) const { return nodes.at(id); }

    Node &add(std::int64_t parent, const std::string &kind, std::int64_t pos) {
        std::int64_t id = next++;
        Node &n = nodes[id];
        n.id = id;
        n.parent = parent;
        n.kind = kind;
        if (parent == 0) {
            root = id;
        } else {
            auto &kids = at(parent).kids;
            if (pos < 0) kids.push_back(id);
            else kids.insert(kids.begin() + pos, id);
        }
        return n;
    }

    // (id, depth) pairs of a subtree in document order.
    std::vector<std::pair<std::int64_t, std::int64_t>> order(std::int64_t start) const {
        std::vector<std::pair<std::int64_t, std::int64_t>> out, stack{{start, 0}};
        while (!stack.empty()) {
            auto top = stack.back();
            stack.pop_back();
            out.push_back(top);
            const auto &kids = at(top.first).kids;
            for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.emplace_back(*it, top.second + 1);
        }
        return out;
    }

    std::int64_t columns_of_row(std::int64_t row) const { return at(at(row).parent).columns; }

    std::string inline_text(std::int64_t id) const {
        const Node &n = at(id);
        if (n.kind == "span") return wrap(n.style) + n.text + wrap(n.style);
        std::string out;
        for (auto k : n.kids) out += inline_text(k);
        return out;
    }

    std::vector<std::string> lines(std::int64_t id) const {
        const Node &n = at(id);
        if (n.kind == "list" || n.kind == "table") {
            std::vector<std::string> out;
            for (auto k : n.kids) out.push_back(lines(k).front());
            return out;
        }
        if (n.kind == "item") {
            const Node &list = at(n.parent);
            std::string mark = "- ";
            if (list.ordered) {
                auto pos = std::find(list.kids.begin(), list.kids.end(), id) - list.kids.begin();
                mark = std::to_string(pos + 1) + ". ";
            }
            return {mark + inline_text(id)};
        }
        std::string out = "|";
        for (auto k : n.kids) out += " " + inline_text(k) + " |";
        return {out};
    }

    // The blocks of a node, each a list of lines; depth counts the sections above it.
    void blocks(std::int64_t id, int depth, std::vector<std::vector<std::string>> &out) const {
        const Node &n = at(id);
        if (n.kind == "section") {
            out.push_back({std::string(static_cast<std::size_t>(depth) + 1, '#') + " " + n.text});
            for (auto k : n.kids) blocks(k, depth + 1, out);
        } else if (n.kind == "root") {
            for (auto k : n.kids) blocks(k, depth, out);
        } else if (!n.kids.empty()) {
            out.push_back(n.kind == "para" ? std::vector<std::string>{inline_text(id)} : lines(id));
        }
    }

    std::string render(std::int64_t id) const {
        const Node &n = at(id);
        std::vector<std::string> out;
        if (n.kind == "root" || n.kind == "section" || n.kind == "para" || n.kind == "list" || n.kind == "table") {
            int depth = 0;
            for (auto p = n.parent; p != 0; p = at(p).parent)
                if (at(p).kind == "section") depth++;
            std::vector<std::vector<std::string>> bs;
            blocks(id, depth, bs);
            for (const auto &b : bs) {
                if (!out.empty()) out.emplace_back();
                out.insert(out.end(), b.begin(), b.end());
            }
        } else if (n.kind == "item" || n.kind == "row") {
            out = lines(id);
        } else {
            out = {inline_text(id)};
        }
        std::string s;
        for (const auto &l : out) s += l + "\n";
        return s;
    }
};

inline std::string line(const Node &n) {
    std::string head = "node " + std::to_string(n.id) + " " + std::to_string(n.parent) + " " + n.kind;
    if (n.kind == "section") return head + " " + n.text;
    if (n.kind == "span") return head + " " + n.style + " " + n.text;
    if (n.kind == "list") return head + (n.ordered ? " ordered" : " bullet");
    if (n.kind == "table") return head + " " + std::to_string(n.columns);
    return head;
}

inline bool chars_ok(const std::string &s, std::size_t lo, std::size_t hi, const char *extra, bool any_printable) {
    if (s.size() < lo || s.size() > hi) return false;
    return std::all_of(s.begin(), s.end(), [&](char c) {
        if (any_printable) return c >= ' ' && c <= '~';
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c != '\0' && std::string(extra).find(c) != std::string::npos);
    });
}

inline void check_name(const std::string &s) {
    if (!chars_ok(s, 1, 16, "_", false)) throw Invalid("bad document name " + s);
}
inline void check_text(const std::string &s) {
    if (!chars_ok(s, 1, 64, "", true)) throw Invalid("bad text " + s);
}
inline void check_key(const std::string &s) {
    if (!chars_ok(s, 1, 16, "_-", false)) throw Invalid("bad key " + s);
}
inline void check_value(const std::string &s) {
    if (!chars_ok(s, 1, 32, "_.:-", false)) throw Invalid("bad value " + s);
}
inline void check_style(const std::string &s) {
    if (s != "plain" && s != "bold" && s != "italic" && s != "code") throw Invalid("bad style " + s);
}
inline void check_limit(std::int64_t v, std::int64_t hi) {
    if (v < 1 || v > hi) throw Invalid("bad limit " + std::to_string(v));
}
inline void check_index(std::int64_t index, std::size_t count) {
    if (index < -1 || index > static_cast<std::int64_t>(count)) throw Invalid("bad index " + std::to_string(index));
}

inline void set_attr(Node &n, const std::string &key, const std::string &value) {
    if (!n.attrs.count(key) && n.attrs.size() >= kMaxAttrs) throw Invalid("node " + std::to_string(n.id) + " has 8 attributes");
    n.attrs[key] = value;
}

struct Draft {
    std::string name;
    Doc doc;
    std::vector<std::int64_t> stack;
    std::int64_t at = -1;
    bool fresh = false, closed = false, broken = false;
    std::int64_t made = 0, last = 0;
};

inline std::int64_t num(const std::string &s) {
    try {
        return std::stoll(s);
    } catch (const std::exception &) {
        return 0;
    }
}

struct Store {
    std::map<std::string, Doc> docs;
    std::set<std::int64_t> snags, stalls;
    std::set<std::string> locks;
    std::vector<Draft> drafts;
    std::int64_t made = 0, tried = 0, calls = 0;
    std::string save;

    void parse(const std::string &text) {
        std::istringstream in(text);
        std::string ln;
        Doc *cur = nullptr;
        while (std::getline(in, ln)) {
            std::istringstream f(ln);
            std::string op, a, b, c;
            f >> op >> a >> b >> c;
            if (op == "doc" && !b.empty()) {
                cur = &docs[a];
                cur->next = num(b);
            } else if (op == "node" && cur && !c.empty()) {
                // Texts keep their spaces, so the line is cut by position.
                std::size_t pos = 0;
                for (int i = 0; i < 4 && pos != std::string::npos; i++) {
                    pos = ln.find(' ', pos);
                    if (pos != std::string::npos) pos++;
                }
                std::string rest = pos == std::string::npos ? "" : ln.substr(pos);
                Node n;
                n.id = num(a);
                n.parent = num(b);
                n.kind = c;
                if (c == "section") {
                    n.text = rest;
                } else if (c == "span") {
                    auto sp = rest.find(' ');
                    n.style = rest.substr(0, sp);
                    n.text = sp == std::string::npos ? "" : rest.substr(sp + 1);
                } else if (c == "list") {
                    n.ordered = rest == "ordered";
                } else if (c == "table") {
                    n.columns = num(rest);
                }
                cur->nodes[n.id] = n;
                if (n.parent == 0) cur->root = n.id;
                else cur->at(n.parent).kids.push_back(n.id);
            } else if (op == "attr" && cur && !c.empty()) {
                cur->at(num(a)).attrs[b] = c;
            } else if (op == "snag" && !a.empty()) {
                snags.insert(num(a));
            } else if (op == "stall" && !a.empty()) {
                stalls.insert(num(a));
            }
        }
    }

    std::string dump() const {
        std::string out;
        for (const auto &[name, d] : docs) {
            out += "doc " + name + " " + std::to_string(d.next) + "\n";
            for (const auto &[id, depth] : d.order(d.root)) {
                const Node &n = d.at(id);
                out += line(n) + "\n";
                for (const auto &[k, v] : n.attrs) out += "attr " + std::to_string(id) + " " + k + " " + v + "\n";
            }
        }
        return out;
    }

    void persist() const {
        if (!save.empty()) std::ofstream(save) << dump() << "calls " << calls << "\n";
    }

    // Counts a call, runs it, then saves the store, failed or not.
    template <class F>
    auto call(F f) {
        calls++;
        try {
            auto r = f();
            persist();
            return r;
        } catch (...) {
            persist();
            throw;
        }
    }

    Doc &doc(const std::string &name) {
        auto it = docs.find(name);
        if (it == docs.end()) throw NotFound("no document " + name);
        return it->second;
    }

    void writable(const std::string &name) const {
        if (locks.count(name)) throw Conflict("document " + name + " is locked");
    }

    // The shared checks after the call's own argument checks: the document,
    // its lock when writing, then the node.
    Doc &locate(const std::string &name, std::int64_t id, bool write) {
        Doc &d = doc(name);
        if (write) writable(name);
        if (!d.nodes.count(id)) throw NotFound("no node " + std::to_string(id));
        return d;
    }

    std::size_t open_draft(const std::string &name, Doc d, std::int64_t base, std::int64_t at, bool fresh) {
        locks.insert(name);
        Draft dr;
        dr.name = name;
        dr.doc = std::move(d);
        dr.stack = {base};
        dr.at = at;
        dr.fresh = fresh;
        drafts.push_back(std::move(dr));
        return drafts.size() - 1;
    }

    std::size_t start(const std::string &name) {
        check_name(name);
        if (docs.count(name)) throw Conflict("document " + name + " exists");
        writable(name);
        Doc d;
        d.add(0, "root", -1);
        auto root = d.root;
        return open_draft(name, std::move(d), root, -1, true);
    }

    void live(std::size_t slot) const {
        if (drafts[slot].closed) throw Invalid("builder is closed");
        if (drafts[slot].broken) throw Broken("builder is broken");
    }

    void fits(std::size_t slot, const std::string &kind) const {
        const Draft &d = drafts[slot];
        const Node &top = d.doc.at(d.stack.back());
        if (!holds(top.kind, kind)) throw Nesting("a " + kind + " cannot go in a " + top.kind);
        if (kind == "cell" && static_cast<std::int64_t>(top.kids.size()) >= d.doc.columns_of_row(top.id)) throw Nesting("the row is full");
    }

    Node &make(std::size_t slot, const std::string &kind) {
        made++;
        Draft &d = drafts[slot];
        if (snags.count(made)) {
            d.broken = true;
            throw Broken("the store failed to create a node");
        }
        std::int64_t at = -1;
        if (d.stack.size() == 1 && d.at >= 0) at = d.at++;
        Node &n = d.doc.add(d.stack.back(), kind, at);
        d.made++;
        d.last = n.id;
        return n;
    }

    void close(std::size_t slot, const std::string &kind) {
        live(slot);
        Draft &d = drafts[slot];
        const Node &top = d.doc.at(d.stack.back());
        if (d.stack.size() == 1 || top.kind != kind) throw Nesting("the innermost open node is not a " + kind);
        if (kind == "row" && static_cast<std::int64_t>(top.kids.size()) != d.doc.columns_of_row(top.id)) throw Nesting("the row is not full");
        d.stack.pop_back();
    }

    void span(std::size_t slot, const std::string &text, const std::string &style) {
        Node &n = make(slot, "span");
        n.text = text;
        n.style = style;
    }

    void whole(std::size_t slot, const std::string &kind, const std::string &text) {
        live(slot);
        check_text(text);
        fits(slot, kind);
        auto id = make(slot, kind).id;
        drafts[slot].stack.push_back(id);
        try {
            span(slot, text, "plain");
        } catch (...) {
            drafts[slot].stack.pop_back();
            throw;
        }
        drafts[slot].stack.pop_back();
    }

    std::int64_t seal(std::size_t slot) {
        live(slot);
        if (drafts[slot].stack.size() > 1) throw Nesting("a node is still open");
        tried++;
        if (stalls.count(tried)) throw Busy("the store is busy");
        docs[drafts[slot].name] = drafts[slot].doc;
        discard(slot);
        return drafts[slot].made;
    }

    void discard(std::size_t slot) {
        drafts[slot].closed = true;
        locks.erase(drafts[slot].name);
    }
};

}  // namespace detail

class Client;

// Collects new nodes in a private copy of a document until committed.
class Builder {
  private:
    std::shared_ptr<detail::Store> s_;
    std::size_t slot_;

    template <class F>
    Builder &step(F f) {
        s_->call([&] {
            f(*s_, slot_);
            return 0;
        });
        return *this;
    }

    Builder &opener(const std::string &kind, const std::function<void(detail::Node &)> &set = nullptr) {
        return step([&](detail::Store &s, std::size_t slot) {
            s.live(slot);
            s.fits(slot, kind);
            auto &n = s.make(slot, kind);
            if (set) set(n);
            s.drafts[slot].stack.push_back(n.id);
        });
    }

    Builder &closer(const std::string &kind) {
        return step([&](detail::Store &s, std::size_t slot) { s.close(slot, kind); });
    }

    Builder &add_span(const std::string &text, const std::string &style) {
        return step([&](detail::Store &s, std::size_t slot) {
            s.live(slot);
            detail::check_text(text);
            detail::check_style(style);
            s.fits(slot, "span");
            s.span(slot, text, style);
        });
    }

    Builder(std::shared_ptr<detail::Store> s, std::size_t slot) : s_(std::move(s)), slot_(slot) {}
    friend class Client;

  public:
    // Saves the builder's work and returns how many nodes it made.
    std::int64_t @@dw_commit() {
        return s_->call([&] { return s_->seal(slot_); });
    }

    // Throws the builder's work away.
    void @@dw_abandon() {
        s_->call([&] {
            if (s_->drafts[slot_].closed) throw Invalid("builder is closed");
            s_->discard(slot_);
            return 0;
        });
    }

    // Opens a section with this title.
    Builder &@@dw_open_section(«const std::string &title») {
        return step([&](detail::Store &s, std::size_t slot) {
            s.live(slot);
            detail::check_text(title);
            s.fits(slot, "section");
            auto &n = s.make(slot, "section");
            n.text = title;
            s.drafts[slot].stack.push_back(n.id);
        });
    }

    // Closes the innermost open node, a section.
    Builder &@@dw_close_section() { return closer("section"); }

    // Opens an empty paragraph.
    Builder &@@dw_open_para() { return opener("para"); }

    // Closes the innermost open node, a paragraph.
    Builder &@@dw_close_para() { return closer("para"); }

    // Opens an ordered or bullet list.
    Builder &@@dw_open_list(«bool ordered») {
        return opener("list", [&](detail::Node &n) { n.ordered = ordered; });
    }

    // Closes the innermost open node, a list.
    Builder &@@dw_close_list() { return closer("list"); }

    // Opens an item.
    Builder &@@dw_open_item() { return opener("item"); }

    // Closes the innermost open node, an item.
    Builder &@@dw_close_item() { return closer("item"); }

    // Opens a table with 1 to 8 columns.
    Builder &@@dw_open_table(«std::int64_t columns») {
        return step([&](detail::Store &s, std::size_t slot) {
            s.live(slot);
            if (columns < 1 || columns > 8) throw Invalid("bad column count " + std::to_string(columns));
            s.fits(slot, "table");
            auto &n = s.make(slot, "table");
            n.columns = columns;
            s.drafts[slot].stack.push_back(n.id);
        });
    }

    // Closes the innermost open node, a table.
    Builder &@@dw_close_table() { return closer("table"); }

    // Opens a row.
    Builder &@@dw_open_row() { return opener("row"); }

    // Closes the innermost open node, a full row.
    Builder &@@dw_close_row() { return closer("row"); }

    // Opens a cell.
    Builder &@@dw_open_cell() { return opener("cell"); }

    // Closes the innermost open node, a cell.
    Builder &@@dw_close_cell() { return closer("cell"); }

    // Adds a plain span.
    Builder &@@dw_plain(«const std::string &text») { return add_span(text, "plain"); }

    // Adds a span with this style.
    Builder &@@dw_styled(«const std::string &text, const std::string &style») { return add_span(text, style); }

    // Adds a paragraph holding one plain span.
    Builder &@@dw_para(«const std::string &text») {
        return step([&](detail::Store &s, std::size_t slot) { s.whole(slot, "para", text); });
    }

    // Adds an item holding one plain span.
    Builder &@@dw_item(«const std::string &text») {
        return step([&](detail::Store &s, std::size_t slot) { s.whole(slot, "item", text); });
    }

    // Adds a cell holding one plain span.
    Builder &@@dw_cell(«const std::string &text») {
        return step([&](detail::Store &s, std::size_t slot) { s.whole(slot, "cell", text); });
    }

    // Sets an attribute on the innermost open node.
    Builder &@@dw_attr(«const std::string &key, const std::string &value») {
        return step([&](detail::Store &s, std::size_t slot) {
            s.live(slot);
            detail::check_key(key);
            detail::check_value(value);
            auto &d = s.drafts[slot];
            if (d.stack.size() == 1 && !d.fresh) throw Nesting("the graft's base is not the builder's");
            detail::set_attr(d.doc.at(d.stack.back()), key, value);
        });
    }

    // The id of the last node this builder made, 0 before the first.
    std::int64_t @@dw_last_id() {
        return s_->call([&] {
            s_->live(slot_);
            return s_->drafts[slot_].last;
        });
    }
};

// What @@dw_build runs; a plan fails by throwing.
using Plan = std::function<void(Builder &)>;

class Client {
  private:
    std::shared_ptr<detail::Store> s_;

    template <class F>
    auto read(const std::string &name, std::int64_t id, F f) {
        return s_->call([&] {
            detail::check_name(name);
            auto &d = s_->locate(name, id, false);
            return f(static_cast<const detail::Doc &>(d), d.at(id));
        });
    }

    template <class C, class F>
    auto edit(const std::string &name, std::int64_t id, C check, F f) {
        return s_->call([&] {
            detail::check_name(name);
            check();
            auto &d = s_->locate(name, id, true);
            return f(d, d.at(id));
        });
    }

  public:
    explicit Client(const std::string &text, std::string save) : s_(std::make_shared<detail::Store>()) {
        s_->parse(text);
        s_->save = std::move(save);
    }

    // Up to limit document names after `after`, ascending.
    std::vector<std::string> @@dw_docs(«const std::string &after, std::int64_t limit») {
        return s_->call([&] {
            detail::check_limit(limit, 50);
            std::vector<std::string> out;
            for (const auto &kv : s_->docs)
                if (kv.first > after && static_cast<std::int64_t>(out.size()) < limit) out.push_back(kv.first);
            return out;
        });
    }

    // Whether a document exists.
    bool @@dw_exists(«const std::string &name») {
        return s_->call([&] {
            detail::check_name(name);
            return s_->docs.count(name) > 0;
        });
    }

    // Deletes a document.
    void @@dw_drop(«const std::string &name») {
        s_->call([&] {
            detail::check_name(name);
            s_->doc(name);
            s_->writable(name);
            s_->docs.erase(name);
            return 0;
        });
    }

    // Copies a document to a new name, ids and counter included.
    void @@dw_copy(«const std::string &src, const std::string &dst») {
        s_->call([&] {
            detail::check_name(src);
            detail::check_name(dst);
            detail::Doc d = s_->doc(src);
            s_->writable(dst);
            if (s_->docs.count(dst)) throw Conflict("document " + dst + " exists");
            s_->docs[dst] = std::move(d);
            return 0;
        });
    }

    // Renames a document.
    void @@dw_rename(«const std::string &src, const std::string &dst») {
        s_->call([&] {
            detail::check_name(src);
            detail::check_name(dst);
            detail::Doc d = s_->doc(src);
            s_->writable(src);
            s_->writable(dst);
            if (s_->docs.count(dst)) throw Conflict("document " + dst + " exists");
            s_->docs.erase(src);
            s_->docs[dst] = std::move(d);
            return 0;
        });
    }

    // The number of nodes in a document, root included.
    std::int64_t @@dw_size(«const std::string &name») {
        return s_->call([&] {
            detail::check_name(name);
            return static_cast<std::int64_t>(s_->doc(name).nodes.size());
        });
    }

    // The rendering of a node.
    std::string @@dw_render(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &d, const detail::Node &n) { return d.render(n.id); });
    }

    // A builder for a new document.
    Builder @@dw_begin(«const std::string &name») {
        return Builder(s_, s_->call([&] { return s_->start(name); }));
    }

    // A builder that inserts into node parent of a saved document.
    Builder @@dw_graft(«const std::string &name, std::int64_t parent, std::int64_t index») {
        auto slot = s_->call([&] {
            detail::check_name(name);
            auto &d = s_->locate(name, parent, true);
            const auto &p = d.at(parent);
            if (p.kind == "span") throw Nesting("a span holds no nodes");
            detail::check_index(index, p.kids.size());
            return s_->open_draft(name, d, parent, index, false);
        });
        return Builder(s_, slot);
    }

    // Runs plan on a builder for a new document and commits it when the plan succeeds.
    std::int64_t @@dw_build(«const std::string &name, const Plan &plan») {
        return s_->call([&] {
            auto slot = s_->start(name);
            Builder b(s_, slot);
            try {
                plan(b);
                return s_->seal(slot);
            } catch (...) {
                if (!s_->drafts[slot].closed) s_->discard(slot);
                throw;
            }
        });
    }

    // The id of the root.
    std::int64_t @@dw_root(«const std::string &name») {
        return s_->call([&] {
            detail::check_name(name);
            return s_->doc(name).root;
        });
    }

    // The id of the node's parent, 0 for the root.
    std::int64_t @@dw_parent(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &, const detail::Node &n) { return n.parent; });
    }

    // The ids of the node's children, in order.
    std::vector<std::int64_t> @@dw_children(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &, const detail::Node &n) { return n.kids; });
    }

    // The node's kind.
    std::string @@dw_kind(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &, const detail::Node &n) { return n.kind; });
    }

    // A section's title or a span's text.
    std::string @@dw_text_of(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &, const detail::Node &n) {
            if (n.kind != "section" && n.kind != "span") throw Nesting("a " + n.kind + " has no text of its own");
            return n.text;
        });
    }

    // A span's style.
    std::string @@dw_style_of(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &, const detail::Node &n) {
            if (n.kind != "span") throw Nesting("a " + n.kind + " has no style");
            return n.style;
        });
    }

    // Up to limit nodes in document order after node `after` (0: from the root).
    std::vector<Step> @@dw_walk(«const std::string &name, std::int64_t after, std::int64_t limit») {
        return s_->call([&] {
            detail::check_name(name);
            detail::check_limit(limit, 50);
            auto &d = s_->doc(name);
            if (after != 0 && !d.nodes.count(after)) throw NotFound("no node " + std::to_string(after));
            auto order = d.order(d.root);
            std::size_t start = 0;
            if (after != 0)
                while (order[start].first != after) start++;
            if (after != 0) start++;
            std::vector<Step> out;
            for (std::size_t i = start; i < order.size() && static_cast<std::int64_t>(out.size()) < limit; i++)
                out.push_back({order[i].first, order[i].second, d.at(order[i].first).kind});
            return out;
        });
    }

    // The ids of the nodes whose attribute key is value, in document order.
    std::vector<std::int64_t> @@dw_find(«const std::string &name, const std::string &key, const std::string &value») {
        return s_->call([&] {
            detail::check_name(name);
            detail::check_key(key);
            detail::check_value(value);
            auto &d = s_->doc(name);
            std::vector<std::int64_t> out;
            for (const auto &[id, depth] : d.order(d.root)) {
                const auto &attrs = d.at(id).attrs;
                auto it = attrs.find(key);
                if (it != attrs.end() && it->second == value) out.push_back(id);
            }
            return out;
        });
    }

    // The node's value for key.
    std::string @@dw_get_attr(«const std::string &name, std::int64_t id, const std::string &key») {
        return s_->call([&] {
            detail::check_name(name);
            detail::check_key(key);
            const auto &attrs = s_->locate(name, id, false).at(id).attrs;
            auto it = attrs.find(key);
            if (it == attrs.end()) throw NotFound("node " + std::to_string(id) + " has no " + key);
            return it->second;
        });
    }

    // The node's attributes by ascending key.
    std::vector<std::pair<std::string, std::string>> @@dw_attrs(«const std::string &name, std::int64_t id») {
        return read(name, id, [](const detail::Doc &, const detail::Node &n) {
            return std::vector<std::pair<std::string, std::string>>(n.attrs.begin(), n.attrs.end());
        });
    }

    // Sets an attribute.
    void @@dw_set_attr(«const std::string &name, std::int64_t id, const std::string &key, const std::string &value») {
        edit(name, id, [&] {
            detail::check_key(key);
            detail::check_value(value);
        }, [&](detail::Doc &, detail::Node &n) {
            detail::set_attr(n, key, value);
            return 0;
        });
    }

    // Removes an attribute.
    void @@dw_del_attr(«const std::string &name, std::int64_t id, const std::string &key») {
        edit(name, id, [&] { detail::check_key(key); }, [&](detail::Doc &, detail::Node &n) {
            if (!n.attrs.erase(key)) throw NotFound("node " + std::to_string(id) + " has no " + key);
            return 0;
        });
    }

    // Sets a section's title or a span's text, or replaces an inline holder's spans.
    void @@dw_set_text(«const std::string &name, std::int64_t id, const std::string &text») {
        edit(name, id, [&] { detail::check_text(text); }, [&](detail::Doc &d, detail::Node &n) {
            if (n.kind == "section" || n.kind == "span") {
                n.text = text;
            } else if (n.kind == "para" || n.kind == "item" || n.kind == "cell") {
                auto kids = std::move(n.kids);
                n.kids.clear();
                for (auto k : kids) d.nodes.erase(k);
                d.add(id, "span", -1).text = text;
            } else {
                throw Nesting("a " + n.kind + " has no text");
            }
            return 0;
        });
    }

    // Sets a span's style.
    void @@dw_restyle(«const std::string &name, std::int64_t id, const std::string &style») {
        edit(name, id, [&] { detail::check_style(style); }, [&](detail::Doc &, detail::Node &n) {
            if (n.kind != "span") throw Nesting("a " + n.kind + " has no style");
            n.style = style;
            return 0;
        });
    }

    // Inserts a paragraph holding one plain span and returns its id.
    std::int64_t @@dw_insert_para(«const std::string &name, std::int64_t parent, std::int64_t index, const std::string &text») {
        return edit(name, parent, [&] { detail::check_text(text); }, [&](detail::Doc &d, detail::Node &p) {
            if (!detail::holds(p.kind, "para")) throw Nesting("a " + p.kind + " cannot hold a para");
            detail::check_index(index, p.kids.size());
            auto para = d.add(parent, "para", index).id;
            d.add(para, "span", -1).text = text;
            return para;
        });
    }

    // Deletes a node and everything in it; returns how many nodes went.
    std::int64_t @@dw_delete(«const std::string &name, std::int64_t id») {
        return edit(name, id, [] {}, [&](detail::Doc &d, detail::Node &n) {
            if (n.kind == "root" || n.kind == "cell") throw Nesting("a " + n.kind + " cannot be deleted");
            auto gone = d.order(id);
            auto &kids = d.at(n.parent).kids;
            kids.erase(std::find(kids.begin(), kids.end(), id));
            for (const auto &g : gone) d.nodes.erase(g.first);
            return static_cast<std::int64_t>(gone.size());
        });
    }

    // Moves a node, with everything in it, to position index under a new parent.
    void @@dw_move(«const std::string &name, std::int64_t id, std::int64_t parent, std::int64_t index») {
        edit(name, id, [] {}, [&](detail::Doc &d, detail::Node &n) {
            if (!d.nodes.count(parent)) throw NotFound("no node " + std::to_string(parent));
            if (n.kind == "root" || n.kind == "cell") throw Nesting("a " + n.kind + " cannot be moved");
            for (auto up = parent; up != 0; up = d.at(up).parent)
                if (up == id) throw Nesting("cannot move a node into itself");
            auto &p = d.at(parent);
            if (!detail::holds(p.kind, n.kind)) throw Nesting("a " + n.kind + " cannot go in a " + p.kind);
            if (n.kind == "row" && p.columns != d.columns_of_row(id)) throw Nesting("the tables have different column counts");
            auto inside = std::find(p.kids.begin(), p.kids.end(), id) != p.kids.end();
            detail::check_index(index, p.kids.size() - (inside ? 1 : 0));
            auto &old = d.at(n.parent).kids;
            old.erase(std::find(old.begin(), old.end(), id));
            if (index < 0) p.kids.push_back(id);
            else p.kids.insert(p.kids.begin() + index, id);
            n.parent = parent;
            return 0;
        });
    }
};

// Loads the store. Not counted as a call.
inline Client connect() {
    std::ifstream in("docweave_fixture.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    return Client(ss.str(), "docweave_state.txt");
}

}  // namespace docweave
