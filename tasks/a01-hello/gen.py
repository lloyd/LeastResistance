import string


def solve(inp: str) -> str:
    return "Hello, World!\n"


def public():
    return ["\n", "Goodbye\n", "1 2 3\n4 5 6\n", "Hello, World!\n", "   \n"]


def hidden(rng):
    chars = string.ascii_letters + string.digits + " ,.!?"
    cases = ["\n"]
    for _ in range(29):
        lines = ["".join(rng.choice(chars) for _ in range(rng.randint(0, 60))) for _ in range(rng.randint(1, 20))]
        cases.append("\n".join(lines) + "\n")
    return cases
