use std::io::{self, Read, Write};

fn run(cmd: &str) -> String {
    let (head, text) = cmd.split_once('\t').unwrap();
    let mut f = head.split(' ');
    let op = f.next().unwrap();
    let args: Vec<usize> = f.map(|a| a.parse().unwrap()).collect();
    match op {
        "len" => format!("{} {} {}", text.len(), text.chars().count(), text.encode_utf16().count()),
        "rev" => text.chars().rev().collect(),
        // to_uppercase and to_lowercase follow Unicode; the ASCII variants leave every other character alone.
        "upper" => text.to_ascii_uppercase(),
        "lower" => text.to_ascii_lowercase(),
        "sub" => text.chars().skip(args[0]).take(args[1]).collect(),
        "trunc" => {
            let mut end = args[0].min(text.len());
            while !text.is_char_boundary(end) {
                end -= 1;
            }
            text[..end].to_string()
        }
        "at" => match text.chars().nth(args[0]) {
            Some(c) => format!("U+{:04X}", c as u32),
            None => "none".to_string(),
        },
        "pad" => ".".repeat(args[0].saturating_sub(text.chars().count())) + text,
        _ => {
            let (needle, hay) = text.split_once('\t').unwrap();
            match hay.find(needle) {
                Some(at) => hay[..at].chars().count().to_string(),
                None => "-1".to_string(),
            }
        }
    }
}

fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    // str::lines would also strip a carriage return before each line feed.
    let mut lines = s.split('\n');
    let n: usize = lines.next().unwrap().parse().unwrap();
    let mut out = String::new();
    for cmd in lines.take(n) {
        out += &run(cmd);
        out.push('\n');
    }
    io::stdout().write_all(out.as_bytes()).unwrap();
}
