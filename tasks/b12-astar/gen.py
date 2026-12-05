import heapq

MOVES = ((-1, 0, "U"), (1, 0, "D"), (0, -1, "L"), (0, 1, "R"))


def solve(inp: str) -> str:
    lines = inp.split("\n")
    rows, cols = map(int, lines[0].split())
    grid = lines[1:1 + rows]
    for r in range(rows):
        for c in range(cols):
            if grid[r][c] == "S":
                start = (r, c)
            elif grid[r][c] == "G":
                goal = (r, c)
    gr, gc = goal
    g = {start: 0}
    parent = {}
    closed = set()
    h0 = abs(start[0] - gr) + abs(start[1] - gc)
    heap = [(h0, h0, start[0], start[1])]
    expanded = 0
    while heap:
        f, h, r, c = heapq.heappop(heap)
        if (r, c) in closed or f - h != g[(r, c)]:
            continue
        closed.add((r, c))
        expanded += 1
        if (r, c) == goal:
            break
        for dr, dc, ch in MOVES:
            nr, nc = r + dr, c + dc
            if not (0 <= nr < rows and 0 <= nc < cols) or grid[nr][nc] == "#":
                continue
            cell = grid[nr][nc]
            ng = g[(r, c)] + (int(cell) if cell.isdigit() else 1)
            if ng < g.get((nr, nc), 1 << 62):
                g[(nr, nc)] = ng
                parent[(nr, nc)] = (r, c, ch)
                nh = abs(nr - gr) + abs(nc - gc)
                heapq.heappush(heap, (ng + nh, nh, nr, nc))
    if goal not in closed:
        return f"unreachable\nexpanded {expanded}\n"
    path, cur = [], goal
    while cur != start:
        r, c, ch = parent[cur]
        path.append(ch)
        cur = (r, c)
    return f"cost {g[goal]}\nexpanded {expanded}\npath {''.join(reversed(path))}\n"


def fmt(grid):
    return f"{len(grid)} {len(grid[0])}\n" + "".join(row + "\n" for row in grid)


def public():
    return [
        fmt(["S..", ".#.", "..G"]),
        fmt(["S.#.G"]),
        fmt(["S1111", "9#9#1", "9...G"]),
        fmt(["G", "5", "S"]),
        fmt(["....", ".S#.", ".##G", "...."]),
    ]


def random_grid(rng, rows, cols, wall, digits):
    grid = []
    for _ in range(rows):
        row = []
        for _ in range(cols):
            x = rng.random()
            if x < wall:
                row.append("#")
            elif x < wall + digits:
                row.append(str(rng.randint(1, 9)))
            else:
                row.append(".")
        grid.append(row)
    return place(rng, grid)


def place(rng, grid):
    rows, cols = len(grid), len(grid[0])
    cells = rng.sample(range(rows * cols), 2)
    for k, ch in zip(cells, "SG", strict=True):
        grid[k // cols][k % cols] = ch
    return ["".join(row) for row in grid]


def maze(rng, rows, cols, digits):
    grid = [["#"] * cols for _ in range(rows)]
    grid[0][0] = "."
    stack = [(0, 0)]
    while stack:
        r, c = stack[-1]
        opts = [(r + dr, c + dc, dr, dc) for dr, dc in ((2, 0), (-2, 0), (0, 2), (0, -2))
                if 0 <= r + dr < rows and 0 <= c + dc < cols and grid[r + dr][c + dc] == "#"]
        if not opts:
            stack.pop()
            continue
        nr, nc, dr, dc = rng.choice(opts)
        grid[r + dr // 2][c + dc // 2] = "."
        grid[nr][nc] = "."
        stack.append((nr, nc))
    for r in range(rows):
        for c in range(cols):
            if grid[r][c] == "#" and rng.random() < 0.05:
                grid[r][c] = "."
            if grid[r][c] == "." and rng.random() < digits:
                grid[r][c] = str(rng.randint(1, 9))
    open_cells = [(r, c) for r in range(rows) for c in range(cols) if grid[r][c] != "#"]
    (r1, c1), (r2, c2) = rng.sample(open_cells, 2)
    grid[r1][c1], grid[r2][c2] = "S", "G"
    return ["".join(row) for row in grid]


def hidden(rng):
    cases = [fmt(["SG"]), fmt(["S", "#", "G"]), fmt(["G.S"])]
    cases.append(fmt(random_grid(rng, 500, 500, 0.25, 0.0)))
    cases.append(fmt(random_grid(rng, 400, 500, 0.2, 0.5)))
    cases.append(fmt(maze(rng, 501, 501, 0.3)))
    big = [["."] * 500 for _ in range(500)]
    big[250][0], big[250][499] = "S", "G"
    for r in range(1, 500):
        big[r][300] = "#"
    cases.append(fmt(["".join(row) for row in big]))
    for _ in range(40):
        rows, cols = rng.randint(1, 40), rng.randint(2, 40)
        if rng.random() < 0.3 and rows > 2 and cols > 2:
            cases.append(fmt(maze(rng, rows, cols, rng.choice([0.0, 0.3, 1.0]))))
        else:
            cases.append(fmt(random_grid(rng, rows, cols, rng.choice([0.0, 0.1, 0.3, 0.45]),
                                         rng.choice([0.0, 0.2, 1.0]))))
    return cases
