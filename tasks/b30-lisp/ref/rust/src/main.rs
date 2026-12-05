use std::cell::RefCell;
use std::collections::HashMap;
use std::io::{self, Read};
use std::rc::Rc;

#[derive(Clone)]
enum V {
    Int(i64),
    Bool(bool),
    Sym(Rc<str>),
    Nil,
    Pair(Rc<(V, V)>),
    Lambda(Rc<Lambda>),
    Builtin(&'static str),
}

struct Lambda {
    params: Vec<V>,
    body: Vec<V>,
    env: Rc<Env>,
}

struct Env {
    vars: RefCell<HashMap<Rc<str>, V>>,
    parent: Option<Rc<Env>>,
}

type R = Result<V, String>;

const BUILTINS: [(&str, usize, usize); 15] = [
    ("+", 0, usize::MAX),
    ("*", 0, usize::MAX),
    ("-", 1, usize::MAX),
    ("quotient", 2, 2),
    ("remainder", 2, 2),
    ("=", 2, 2),
    ("<", 2, 2),
    (">", 2, 2),
    ("cons", 2, 2),
    ("car", 1, 1),
    ("cdr", 1, 1),
    ("list", 0, usize::MAX),
    ("null?", 1, 1),
    ("pair?", 1, 1),
    ("not", 1, 1),
];

impl Env {
    fn new(parent: Option<Rc<Env>>) -> Rc<Env> {
        Rc::new(Env { vars: RefCell::new(HashMap::new()), parent })
    }

    fn find(self: &Rc<Env>, name: &str) -> Result<Rc<Env>, String> {
        let mut e = self.clone();
        loop {
            if e.vars.borrow().contains_key(name) {
                return Ok(e);
            }
            e = e.parent.clone().ok_or_else(|| format!("unbound symbol: {name}"))?;
        }
    }
}

fn from_list(items: Vec<V>) -> V {
    items.into_iter().rev().fold(V::Nil, |tail, x| V::Pair(Rc::new((x, tail))))
}

fn to_list(mut x: &V) -> Vec<V> {
    let mut out = vec![];
    while let V::Pair(p) = x {
        out.push(p.0.clone());
        x = &p.1;
    }
    out
}

fn sym_name(x: &V) -> Rc<str> {
    match x {
        V::Sym(s) => s.clone(),
        _ => unreachable!("programs are well formed"),
    }
}

fn read(toks: &[&str], pos: &mut usize) -> V {
    let t = toks[*pos];
    *pos += 1;
    match t {
        "(" => {
            let mut items = vec![];
            while toks[*pos] != ")" {
                items.push(read(toks, pos));
            }
            *pos += 1;
            from_list(items)
        }
        "'" => from_list(vec![V::Sym("quote".into()), read(toks, pos)]),
        "#t" | "#f" => V::Bool(t == "#t"),
        _ => {
            let digits = t.strip_prefix('-').unwrap_or(t);
            if !digits.is_empty() && digits.bytes().all(|c| c.is_ascii_digit()) {
                V::Int(t.parse().unwrap())
            } else {
                V::Sym(t.into())
            }
        }
    }
}

fn show(x: &V) -> String {
    match x {
        V::Int(n) => n.to_string(),
        V::Bool(b) => (if *b { "#t" } else { "#f" }).to_string(),
        V::Sym(s) => s.to_string(),
        V::Nil => "()".to_string(),
        V::Lambda(_) | V::Builtin(_) => "#<procedure>".to_string(),
        V::Pair(_) => {
            let mut parts = vec![];
            let mut x = x;
            while let V::Pair(p) = x {
                parts.push(show(&p.0));
                x = &p.1;
            }
            if !matches!(x, V::Nil) {
                parts.extend([".".to_string(), show(x)]);
            }
            format!("({})", parts.join(" "))
        }
    }
}

fn ints(xs: &[V]) -> Result<Vec<i64>, String> {
    xs.iter().map(|x| if let V::Int(n) = x { Ok(*n) } else { Err("type error".to_string()) }).collect()
}

fn apply_builtin(name: &str, xs: Vec<V>) -> R {
    let pair = |x: &V| if let V::Pair(p) = x { Ok(p.clone()) } else { Err("type error".to_string()) };
    Ok(match name {
        "cons" => V::Pair(Rc::new((xs[0].clone(), xs[1].clone()))),
        "car" => pair(&xs[0])?.0.clone(),
        "cdr" => pair(&xs[0])?.1.clone(),
        "list" => from_list(xs),
        "null?" => V::Bool(matches!(xs[0], V::Nil)),
        "pair?" => V::Bool(matches!(xs[0], V::Pair(_))),
        "not" => V::Bool(matches!(xs[0], V::Bool(false))),
        _ => {
            let n = ints(&xs)?;
            match name {
                "+" => V::Int(n.iter().sum()),
                "*" => V::Int(n.iter().product()),
                "-" if n.len() == 1 => V::Int(-n[0]),
                "-" => V::Int(n[1..].iter().fold(n[0], |a, b| a - b)),
                "quotient" | "remainder" if n[1] == 0 => return Err("division by zero".to_string()),
                "quotient" => V::Int(n[0] / n[1]),
                "remainder" => V::Int(n[0] % n[1]),
                "=" => V::Bool(n[0] == n[1]),
                "<" => V::Bool(n[0] < n[1]),
                _ => V::Bool(n[0] > n[1]),
            }
        }
    })
}

fn run(forms: &[V], env: &Rc<Env>) -> R {
    let mut v = V::Nil;
    for f in forms {
        v = eval(f, env)?;
    }
    Ok(v)
}

fn eval(x: &V, env: &Rc<Env>) -> R {
    let p = match x {
        V::Sym(s) => return Ok(env.find(s)?.vars.borrow()[s].clone()),
        V::Pair(p) => p,
        _ => return Ok(x.clone()),
    };
    let args = to_list(&p.1);
    if let V::Sym(head) = &p.0 {
        match &**head {
            "quote" => return Ok(args[0].clone()),
            "if" => {
                let c = eval(&args[0], env)?;
                return eval(&args[if matches!(c, V::Bool(false)) { 2 } else { 1 }], env);
            }
            "define" => {
                let (name, v) = match &args[0] {
                    V::Pair(sig) => {
                        let f = Lambda { params: to_list(&sig.1), body: args[1..].to_vec(), env: env.clone() };
                        (sig.0.clone(), V::Lambda(Rc::new(f)))
                    }
                    name => (name.clone(), eval(&args[1], env)?),
                };
                env.vars.borrow_mut().insert(sym_name(&name), v);
                return Ok(name);
            }
            "set!" => {
                let v = eval(&args[1], env)?;
                let name = sym_name(&args[0]);
                env.find(&name)?.vars.borrow_mut().insert(name, v.clone());
                return Ok(v);
            }
            "lambda" => {
                let f = Lambda { params: to_list(&args[0]), body: args[1..].to_vec(), env: env.clone() };
                return Ok(V::Lambda(Rc::new(f)));
            }
            "let" => {
                let frame = Env::new(Some(env.clone()));
                for b in to_list(&args[0]) {
                    let b = to_list(&b);
                    let v = eval(&b[1], env)?;
                    frame.vars.borrow_mut().insert(sym_name(&b[0]), v);
                }
                return run(&args[1..], &frame);
            }
            "begin" => return run(&args, env),
            _ => {}
        }
    }
    let f = eval(&p.0, env)?;
    let vals = args.iter().map(|a| eval(a, env)).collect::<Result<Vec<_>, _>>()?;
    match f {
        V::Builtin(name) => {
            let &(_, lo, hi) = BUILTINS.iter().find(|b| b.0 == name).unwrap();
            if vals.len() < lo || vals.len() > hi {
                return Err("wrong number of arguments".to_string());
            }
            apply_builtin(name, vals)
        }
        V::Lambda(f) => {
            if vals.len() != f.params.len() {
                return Err("wrong number of arguments".to_string());
            }
            let frame = Env::new(Some(f.env.clone()));
            for (p, v) in f.params.iter().zip(vals) {
                frame.vars.borrow_mut().insert(sym_name(p), v);
            }
            run(&f.body, &frame)
        }
        _ => Err("not a procedure".to_string()),
    }
}

fn main() {
    let mut src = String::new();
    io::stdin().read_to_string(&mut src).unwrap();
    let spaced = src.replace('(', " ( ").replace(')', " ) ").replace('\'', " ' ");
    let toks: Vec<&str> = spaced.split_whitespace().collect();
    let global = Env::new(None);
    for (name, _, _) in BUILTINS {
        global.vars.borrow_mut().insert(name.into(), V::Builtin(name));
    }
    let mut out = String::new();
    let mut pos = 0;
    while pos < toks.len() {
        let form = read(&toks, &mut pos);
        let is_define = matches!(&form, V::Pair(p) if matches!(&p.0, V::Sym(s) if &**s == "define"));
        match eval(&form, &global) {
            Err(e) => out += &format!("error: {e}\n"),
            Ok(v) if !is_define => out += &(show(&v) + "\n"),
            Ok(_) => {}
        }
    }
    print!("{out}");
}
