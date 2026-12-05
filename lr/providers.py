import json
import time
from dataclasses import dataclass, field

from .prompt import TOOLS


@dataclass
class ToolCall:
    id: str
    name: str
    input: dict


@dataclass
class Turn:
    text: str
    calls: list
    stop: str
    usage: dict
    seconds: float
    raw: list = field(default_factory=list)


def empty_usage():
    return {"input": 0, "cache_write": 0, "cache_read": 0, "output": 0}


class Provider:
    """A model behind a conversation. `name` and `model` identify it in rows;
    `tokenizer` names whose token counts its rows use."""

    name = "abstract"

    def __init__(self, model: str, effort: str | None = None):
        self.model = model
        self.effort = effort

    @property
    def tokenizer(self) -> str:
        return f"{self.name}:{self.model}"

    def settings(self) -> dict:
        return {"effort": self.effort or "default", "thinking": "default"}

    def conversation(self, system: str, user: str, ctx: dict) -> "Conversation":
        raise NotImplementedError

    def count_tokens(self, text: str) -> int:
        raise NotImplementedError


class Conversation:
    def next(self, max_output: int, timeout: float) -> Turn:
        raise NotImplementedError

    def reply(self, results: list[tuple[str, str, bool]]):
        """Results for the last turn's calls, as (call id, text, is_error)."""
        raise NotImplementedError


class AnthropicProvider(Provider):
    name = "anthropic"

    def __init__(self, model="claude-opus-5-5", effort=None):
        super().__init__(model, effort)
        import anthropic
        self.client = anthropic.Anthropic(max_retries=8)
        self._overhead = None

    def count_tokens(self, text):
        # The endpoint counts a whole message, so subtract what a one-byte
        # message costs beyond its byte.
        def raw(t):
            return self.client.messages.count_tokens(model=self.model, messages=[{"role": "user", "content": t}]).input_tokens
        if self._overhead is None:
            self._overhead = raw("a") - 1
        return max(1, raw(text) - self._overhead)

    def conversation(self, system, user, ctx):
        return AnthropicConversation(self, system, user)


class AnthropicConversation(Conversation):
    def __init__(self, provider, system, user):
        self.p = provider
        self.system = system
        self.messages = [{"role": "user", "content": user}]

    def next(self, max_output, timeout):
        kwargs = dict(model=self.p.model, max_tokens=max_output, system=self.system, tools=TOOLS,
                      messages=self.messages, cache_control={"type": "ephemeral"})
        if self.p.effort:
            kwargs["output_config"] = {"effort": self.p.effort}
        start = time.monotonic()
        with self.p.client.with_options(timeout=max(timeout, 1)).messages.stream(**kwargs) as stream:
            msg = stream.get_final_message()
        seconds = time.monotonic() - start
        self.messages.append({"role": "assistant", "content": msg.content})
        u = msg.usage
        usage = {"input": u.input_tokens, "cache_write": u.cache_creation_input_tokens or 0,
                 "cache_read": u.cache_read_input_tokens or 0, "output": u.output_tokens}
        text = "".join(b.text for b in msg.content if b.type == "text")
        calls = [ToolCall(b.id, b.name, dict(b.input)) for b in msg.content if b.type == "tool_use"]
        return Turn(text, calls, msg.stop_reason, usage, seconds, [b.model_dump() for b in msg.content])

    def reply(self, results):
        self.messages.append({"role": "user", "content": [
            {"type": "tool_result", "tool_use_id": cid, "content": text, "is_error": err}
            for cid, text, err in results]})


class ReferenceProvider(Provider):
    """A scripted agent that writes the reference solution, builds it, runs
    the first public case and submits. It exercises the whole loop without a
    model. Its tokenizer counts bytes."""

    name = "reference"

    def __init__(self, model="scripted", effort=None):
        super().__init__(model, effort)

    def count_tokens(self, text):
        return len(text.encode())

    def conversation(self, system, user, ctx):
        return ReferenceConversation(self, ctx)


class ReferenceConversation(Conversation):
    def __init__(self, provider, ctx):
        lang, task = ctx["lang"], ctx["task"]
        self.p = provider
        self.script = [
            ("write_file", {"path": lang.source, "content": task.reference(lang).read_text()}),
            ("build", {}),
            ("run", {"stdin": task.public()[0].input.decode()}),
            ("submit", {}),
        ]
        self.step = 0

    def next(self, max_output, timeout):
        name, inp = self.script[self.step]
        self.step += 1
        out = self.p.count_tokens(json.dumps(inp))
        if out > max_output:
            return Turn("", [], "max_tokens", {**empty_usage(), "output": max_output}, 0.0)
        return Turn("", [ToolCall(f"call_{self.step}", name, inp)], "tool_use", {**empty_usage(), "output": out}, 0.0)

    def reply(self, results):
        pass


PROVIDERS = {"anthropic": AnthropicProvider, "reference": ReferenceProvider}


def make(name: str, model: str | None, effort: str | None) -> Provider:
    cls = PROVIDERS[name]
    return cls(model, effort) if model else cls(effort=effort)
