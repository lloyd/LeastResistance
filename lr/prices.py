"""List prices in USD per million tokens, frozen on the release date so cost
is comparable across runs. Cache writes are the 5-minute rate, 1.25x input.
Cache reads are the published rate for Fable 5.2, Opus 5.5 and Sonnet 5.5,
and the standard 0.1x input for the rest."""

FROZEN = "2026-11-03"

PRICES = {
    # model: (input, output, cache_read)
    "claude-fable-5-2": (8.00, 40.00, 0.20),
    "claude-fable-5-1": (10.00, 50.00, 1.00),
    "claude-opus-5-5": (4.00, 20.00, 0.20),
    "claude-opus-5": (5.00, 25.00, 0.50),
    "claude-opus-4-8": (5.00, 25.00, 0.50),
    "claude-sonnet-5-5": (2.00, 10.00, 0.10),
    "claude-sonnet-5": (2.00, 10.00, 0.20),
    "claude-haiku-5-5": (0.10, 0.50, 0.01),
    "scripted": (0.0, 0.0, 0.0),
}


def cost(model: str, usage: dict) -> float | None:
    model = model.split("anthropic.")[-1].split("@")[0]
    if model not in PRICES:
        return None
    inp, out, read = PRICES[model]
    write = inp * 1.25
    return (usage["input"] * inp + usage["cache_write"] * write + usage["cache_read"] * read
            + usage["output"] * out) / 1e6
