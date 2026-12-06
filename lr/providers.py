import json
import time
from dataclasses import dataclass, field

from .prompt import TOOLS


# One response may use this many output tokens; the trial budget can be larger.
TURN_TOKENS = 64_000


class ContextBudget(Exception):
    """The conversation no longer fits the model's context. A provider or
    plug-in raises it so the trial ends as context_budget, not provider_error.
    (Errors whose message says so are recognized without it.)"""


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
    `tokenizer` names whose token counts its rows use.

    A plug-in subclasses this, implements conversation() and count_tokens(),
    takes model= and effort= plus any --opt key=value as keyword arguments, and
    is named on the command line as module:Class or path/file.py:Class."""

    name = "abstract"

    def __init__(self, model: str, effort: str | None = None):
        self.model = model
        self.effort = effort

    @property
    def tokenizer(self) -> str:
        return f"{self.name}:{self.model}"

    def settings(self) -> dict:
        return {"effort": self.effort or "default", "thinking": "default"}

    def base_name(self) -> str:
        """The built-in provider this one is or extends: a plug-in keeps its
        own spec as its name, so rows can tell a gateway from the real thing."""
        for cls in type(self).__mro__:
            if cls in PROVIDERS.values():
                return cls.name
        return "plugin"

    def conversation(self, system: str, user: str, ctx: dict) -> "Conversation":
        raise NotImplementedError

    def count_tokens(self, text: str) -> int:
        raise NotImplementedError

    def check(self) -> str:
        """One cheap round trip, for lr doctor."""
        t = self.conversation("Answer with the single word OK.", "Are you there?", {}).next(256, 120)
        return f"stop {t.stop}, {t.usage['input']} in, {t.usage['output']} out, {t.seconds:.1f}s: {t.text.strip()[:40]!r}"


class Conversation:
    def next(self, max_output: int, timeout: float) -> Turn:
        raise NotImplementedError

    def reply(self, results: list[tuple[str, str, bool]]):
        """Results for the last turn's calls, as (call id, text, is_error)."""
        raise NotImplementedError


class AnthropicProvider(Provider):
    """Claude through the official SDK. Options (all strings, from --opt):

    platform     anthropic (default), bedrock (Mantle), bedrock-runtime, vertex or foundry
    base_url     a gateway or proxy in front of the platform
    header       extra request header, "Name: value"; repeat --opt for several
    cert, key    client certificate and key files, for mTLS gateways
    ca           CA bundle to verify the gateway with
    region       AWS or Google Cloud region; project: Google Cloud project
    token_count  auto (default), api (count_tokens only) or probe (a one-token request)
    turn_tokens  most output tokens one response may use (default 64000); the trial budget can be larger
    """

    name = "anthropic"
    CLIENTS = {"anthropic": "Anthropic", "bedrock": "AnthropicBedrockMantle", "bedrock-runtime": "AnthropicBedrock",
               "vertex": "AnthropicVertex", "foundry": "AnthropicFoundry"}

    def __init__(self, model="claude-opus-5-5", effort=None, platform="anthropic", base_url=None, header=(),
                 cert=None, key=None, ca=None, region=None, project=None, token_count="auto",
                 turn_tokens=None):
        super().__init__(model, effort)
        import inspect

        import anthropic
        if platform not in self.CLIENTS:
            raise SystemExit(f"unknown platform {platform!r}; choose from {', '.join(self.CLIENTS)}")
        self.platform = platform
        cls = getattr(anthropic, self.CLIENTS[platform])
        headers = dict(h.split(":", 1) for h in ([header] if isinstance(header, str) else header))
        kw = {"max_retries": 8, "base_url": base_url, "default_headers": {k.strip(): v.strip() for k, v in headers.items()},
              "aws_region": region, "region": region, "project_id": project}
        if cert or ca:
            kw["http_client"] = anthropic.DefaultHttpxClient(cert=(cert, key) if key else cert, verify=ca or True)
        accepted = inspect.signature(cls.__init__).parameters
        self.client = cls(**{k: v for k, v in kw.items() if v not in (None, {}) and k in accepted})
        if token_count not in ("auto", "api", "probe"):
            raise SystemExit("token_count must be auto, api or probe")
        self.token_count = token_count
        self.turn_tokens = int(turn_tokens or TURN_TOKENS)
        self._overhead = None

    @property
    def tokenizer(self) -> str:
        return f"{self.name}:{_bare_model(self.model)}"

    def _raw_count(self, text):
        msgs = [{"role": "user", "content": text}]
        if self.token_count != "probe":
            try:
                return self.client.messages.count_tokens(model=self.model, messages=msgs).input_tokens
            except Exception:
                if self.token_count == "api":
                    raise
                # Some gateways reject the count endpoint; every one serves
                # messages, and a request reports its own input tokens.
                self.token_count = "probe"
        return self.client.messages.create(model=self.model, max_tokens=16, messages=msgs).usage.input_tokens

    def count_tokens(self, text):
        # Subtract what a one-byte message costs beyond its byte.
        if self._overhead is None:
            self._overhead = self._raw_count("a") - 1
        return max(1, self._raw_count(text) - self._overhead)

    def conversation(self, system, user, ctx):
        return AnthropicConversation(self, system, user)


def _bare_model(model: str) -> str:
    """claude-opus-5-5 from anthropic.claude-opus-5-5, us.anthropic.claude-opus-5-5 or claude-opus-5-5@x."""
    return model.split("anthropic.")[-1].split("@")[0]


class AnthropicConversation(Conversation):
    def __init__(self, provider, system, user):
        self.p = provider
        self.system = system
        self.messages = [{"role": "user", "content": user}]

    def next(self, max_output, timeout):
        cap = getattr(self.p, "turn_tokens", TURN_TOKENS)
        kwargs = dict(model=self.p.model, max_tokens=min(max_output, cap), system=self.system, tools=TOOLS,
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

    def check(self):
        return "scripted agent: nothing to authenticate"

    def count_tokens(self, text):
        return len(text.encode())

    def conversation(self, system, user, ctx):
        return ReferenceConversation(self, ctx)


class ReferenceConversation(Conversation):
    def __init__(self, provider, ctx):
        lang, task = ctx["lang"], ctx["task"]
        self.p = provider
        self.script = [
            ("write_file", {"path": lang.source, "content": task.reference_text(lang)}),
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


def load_class(spec: str):
    """A built-in provider name, or module:Class, or path/to/file.py:Class."""
    if spec in PROVIDERS:
        return PROVIDERS[spec]
    if ":" not in spec:
        raise SystemExit(f"unknown provider {spec!r}: use {', '.join(PROVIDERS)} or module:Class")
    import importlib
    import importlib.util
    mod_name, cls_name = spec.rsplit(":", 1)
    if mod_name.endswith(".py"):
        spec_ = importlib.util.spec_from_file_location(f"lr_provider_{abs(hash(mod_name))}", mod_name)
        mod = importlib.util.module_from_spec(spec_)
        spec_.loader.exec_module(mod)
    else:
        mod = importlib.import_module(mod_name)
    cls = getattr(mod, cls_name)
    if not (isinstance(cls, type) and issubclass(cls, Provider)):
        raise SystemExit(f"{spec} is not a subclass of lr.providers.Provider")
    return cls


def parse_opts(pairs: list[str] | None) -> dict:
    """--opt key=value pairs; a repeated key collects a list."""
    opts = {}
    for p in pairs or []:
        k, sep, v = p.partition("=")
        if not sep:
            raise SystemExit(f"--opt wants key=value, got {p!r}")
        if k in opts:
            opts[k] = (opts[k] if isinstance(opts[k], list) else [opts[k]]) + [v]
        else:
            opts[k] = v
    return opts


def make(name: str, model: str | None, effort: str | None, opts: dict | None = None) -> Provider:
    cls = load_class(name)
    kw = dict(opts or {})
    if model:
        kw["model"] = model
    p = cls(effort=effort, **kw)
    if name not in PROVIDERS:
        p.name = name
    return p
