#include <cstdint>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

struct Env;
struct Value;
using Ptr = std::shared_ptr<Value>;

struct Value {
    enum Kind { INT, BOOL, SYM, NIL, PAIR, LAMBDA, BUILTIN } kind = NIL;
    int64_t n = 0;
    std::string name;
    Ptr car, cdr;
    std::vector<Ptr> params, body;
    std::shared_ptr<Env> env;
};

struct LispError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Env {
    std::map<std::string, Ptr> vars;
    std::shared_ptr<Env> parent;

    Env *find(const std::string &name) {
        for (Env *e = this; e != nullptr; e = e->parent.get()) {
            if (e->vars.contains(name)) return e;
        }
        throw LispError("unbound symbol: " + name);
    }
};

Ptr make(Value::Kind kind, int64_t n = 0, std::string name = "") {
    auto v = std::make_shared<Value>();
    v->kind = kind;
    v->n = n;
    v->name = std::move(name);
    return v;
}

const Ptr NIL = make(Value::NIL);

Ptr cons(Ptr a, Ptr b) {
    auto v = make(Value::PAIR);
    v->car = std::move(a);
    v->cdr = std::move(b);
    return v;
}

Ptr fromList(const std::vector<Ptr> &items) {
    Ptr out = NIL;
    for (auto it = items.rbegin(); it != items.rend(); ++it) out = cons(*it, out);
    return out;
}

std::vector<Ptr> toList(Ptr x) {
    std::vector<Ptr> out;
    for (; x->kind == Value::PAIR; x = x->cdr) out.push_back(x->car);
    return out;
}

bool isInt(const std::string &t) {
    size_t start = t[0] == '-' ? 1 : 0;
    if (start == t.size()) return false;
    for (size_t i = start; i < t.size(); i++) {
        if (t[i] < '0' || t[i] > '9') return false;
    }
    return true;
}

Ptr read(const std::vector<std::string> &toks, size_t &pos) {
    const std::string &t = toks[pos++];
    if (t == "(") {
        std::vector<Ptr> items;
        while (toks[pos] != ")") items.push_back(read(toks, pos));
        pos++;
        return fromList(items);
    }
    if (t == "'") return fromList({make(Value::SYM, 0, "quote"), read(toks, pos)});
    if (isInt(t)) return make(Value::INT, std::stoll(t));
    if (t == "#t" || t == "#f") return make(Value::BOOL, t == "#t" ? 1 : 0);
    return make(Value::SYM, 0, t);
}

std::string show(Ptr x) {
    switch (x->kind) {
    case Value::INT: return std::to_string(x->n);
    case Value::BOOL: return x->n != 0 ? "#t" : "#f";
    case Value::SYM: return x->name;
    case Value::NIL: return "()";
    case Value::PAIR: break;
    default: return "#<procedure>";
    }
    std::string out = "(";
    for (; x->kind == Value::PAIR; x = x->cdr) out += (out.size() > 1 ? " " : "") + show(x->car);
    if (x->kind != Value::NIL) out += " . " + show(x);
    return out + ")";
}

const std::map<std::string, std::pair<size_t, size_t>> ARITY = {
    {"+", {0, SIZE_MAX}}, {"*", {0, SIZE_MAX}}, {"-", {1, SIZE_MAX}}, {"quotient", {2, 2}},
    {"remainder", {2, 2}}, {"=", {2, 2}}, {"<", {2, 2}}, {">", {2, 2}}, {"cons", {2, 2}}, {"car", {1, 1}},
    {"cdr", {1, 1}}, {"list", {0, SIZE_MAX}}, {"null?", {1, 1}}, {"pair?", {1, 1}}, {"not", {1, 1}}};

Ptr boolean(bool b) { return make(Value::BOOL, b ? 1 : 0); }

Ptr applyBuiltin(const std::string &name, const std::vector<Ptr> &xs) {
    if (name == "cons") return cons(xs[0], xs[1]);
    if (name == "car" || name == "cdr") {
        if (xs[0]->kind != Value::PAIR) throw LispError("type error");
        return name == "car" ? xs[0]->car : xs[0]->cdr;
    }
    if (name == "list") return fromList(xs);
    if (name == "null?") return boolean(xs[0]->kind == Value::NIL);
    if (name == "pair?") return boolean(xs[0]->kind == Value::PAIR);
    if (name == "not") return boolean(xs[0]->kind == Value::BOOL && xs[0]->n == 0);
    std::vector<int64_t> n;
    for (const Ptr &x : xs) {
        if (x->kind != Value::INT) throw LispError("type error");
        n.push_back(x->n);
    }
    if (name == "=") return boolean(n[0] == n[1]);
    if (name == "<") return boolean(n[0] < n[1]);
    if (name == ">") return boolean(n[0] > n[1]);
    if ((name == "quotient" || name == "remainder") && n[1] == 0) throw LispError("division by zero");
    if (name == "quotient") return make(Value::INT, n[0] / n[1]);
    if (name == "remainder") return make(Value::INT, n[0] % n[1]);
    if (name == "-" && n.size() == 1) return make(Value::INT, -n[0]);
    int64_t r = name == "*" ? 1 : name == "-" ? n[0] : 0;
    for (size_t i = name == "-" ? 1 : 0; i < n.size(); i++) {
        r = name == "+" ? r + n[i] : name == "*" ? r * n[i] : r - n[i];
    }
    return make(Value::INT, r);
}

Ptr eval(const Ptr &x, const std::shared_ptr<Env> &env);

Ptr run(const std::vector<Ptr> &forms, size_t first, const std::shared_ptr<Env> &env) {
    Ptr v;
    for (size_t i = first; i < forms.size(); i++) v = eval(forms[i], env);
    return v;
}

Ptr makeLambda(Ptr params, const std::vector<Ptr> &args, const std::shared_ptr<Env> &env) {
    auto f = make(Value::LAMBDA);
    f->params = toList(std::move(params));
    f->body.assign(args.begin() + 1, args.end());
    f->env = env;
    return f;
}

Ptr eval(const Ptr &x, const std::shared_ptr<Env> &env) {
    if (x->kind == Value::SYM) return env->find(x->name)->vars[x->name];
    if (x->kind != Value::PAIR) return x;
    const std::vector<Ptr> args = toList(x->cdr);
    const std::string head = x->car->kind == Value::SYM ? x->car->name : "";
    if (head == "quote") return args[0];
    if (head == "if") {
        Ptr c = eval(args[0], env);
        return eval(c->kind == Value::BOOL && c->n == 0 ? args[2] : args[1], env);
    }
    if (head == "define") {
        if (args[0]->kind == Value::PAIR) {
            env->vars[args[0]->car->name] = makeLambda(args[0]->cdr, args, env);
            return args[0]->car;
        }
        env->vars[args[0]->name] = eval(args[1], env);
        return args[0];
    }
    if (head == "set!") {
        Ptr v = eval(args[1], env);
        env->find(args[0]->name)->vars[args[0]->name] = v;
        return v;
    }
    if (head == "lambda") return makeLambda(args[0], args, env);
    if (head == "let") {
        auto frame = std::make_shared<Env>(Env{{}, env});
        for (const Ptr &b : toList(args[0])) frame->vars[b->car->name] = eval(b->cdr->car, env);
        return run(args, 1, frame);
    }
    if (head == "begin") return run(args, 0, env);
    Ptr f = eval(x->car, env);
    std::vector<Ptr> vals;
    for (const Ptr &a : args) vals.push_back(eval(a, env));
    if (f->kind == Value::BUILTIN) {
        auto [lo, hi] = ARITY.at(f->name);
        if (vals.size() < lo || vals.size() > hi) throw LispError("wrong number of arguments");
        return applyBuiltin(f->name, vals);
    }
    if (f->kind != Value::LAMBDA) throw LispError("not a procedure");
    if (vals.size() != f->params.size()) throw LispError("wrong number of arguments");
    auto frame = std::make_shared<Env>(Env{{}, f->env});
    for (size_t i = 0; i < vals.size(); i++) frame->vars[f->params[i]->name] = vals[i];
    return run(f->body, 0, frame);
}

int main() {
    std::string src{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};
    std::vector<std::string> toks;
    std::string cur;
    for (char c : src + " ") {
        if (c == ' ' || c == '\n' || c == '(' || c == ')' || c == '\'') {
            if (!cur.empty()) toks.push_back(cur);
            cur.clear();
            if (c != ' ' && c != '\n') toks.emplace_back(1, c);
        } else {
            cur += c;
        }
    }
    auto global = std::make_shared<Env>();
    for (const auto &[name, arity] : ARITY) global->vars[name] = make(Value::BUILTIN, 0, name);
    for (size_t pos = 0; pos < toks.size();) {
        Ptr form = read(toks, pos);
        try {
            Ptr v = eval(form, global);
            if (form->kind != Value::PAIR || form->car->kind != Value::SYM || form->car->name != "define") {
                std::cout << show(v) << '\n';
            }
        } catch (const LispError &e) {
            std::cout << "error: " << e.what() << '\n';
        }
    }
}
