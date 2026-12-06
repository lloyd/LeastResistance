from .langs import Lang

# One system prompt for every language. Only the language name and the
# toolchain line differ: anything else would be measured as fluency.
SYSTEM = """You are writing a program in {display}.

Toolchain: {toolchain}

The user's message is a task specification. Write a program that solves it: it reads stdin and writes stdout, and hidden tests compare its stdout byte for byte with the expected output.

You work only through tools:
- write_file(path, content) creates or overwrites a file in the workspace.
- read_file(path) reads a workspace file.
- lint() runs the linter and returns its diagnostics.
- build() compiles the program, or syntax-checks it for interpreted languages.
- run(stdin) runs the program with the given stdin and returns stdout, stderr and the exit code.
- submit() ends the session and grades the workspace against the hidden tests. It can be called once.

Every line the program writes, the last one included, ends with a newline.

Budgets: {max_calls} tool calls, {max_output:,} output tokens and {max_minutes} minutes of tool time (builds, runs and lints). Exceeding any one fails the task."""

MAX_TOOL_CALLS = 40
MAX_OUTPUT_TOKENS = 60_000
# A task whose references are long gets more: the budget must leave room for
# drafts and fixes, and stays the same in every language of the task.
OUTPUT_PER_REFERENCE = 12
# Tool time is budgeted, not wall clock: time spent waiting for the model
# measures the serving hardware. The trial cap only stops a stuck trial.
MAX_TOOL_SECONDS = 20 * 60
MAX_TRIAL_SECONDS = 2 * 60 * 60


def output_budget(largest_reference_tokens: int) -> int:
    return max(MAX_OUTPUT_TOKENS, OUTPUT_PER_REFERENCE * largest_reference_tokens)


def system_prompt(lang: Lang, max_output: int = MAX_OUTPUT_TOKENS) -> str:
    return SYSTEM.format(display=lang.display, toolchain=lang.toolchain, max_calls=MAX_TOOL_CALLS,
                         max_output=max_output, max_minutes=MAX_TOOL_SECONDS // 60)


TOOLS = [
    {"name": "write_file", "description": "Create or overwrite a file in the workspace.",
     "input_schema": {"type": "object", "additionalProperties": False, "required": ["path", "content"],
                      "properties": {"path": {"type": "string", "description": "Path relative to the workspace."},
                                     "content": {"type": "string"}}}},
    {"name": "read_file", "description": "Read a file in the workspace.",
     "input_schema": {"type": "object", "additionalProperties": False, "required": ["path"],
                      "properties": {"path": {"type": "string", "description": "Path relative to the workspace."}}}},
    {"name": "lint", "description": "Run the language's linter on the workspace and return its diagnostics.",
     "input_schema": {"type": "object", "additionalProperties": False, "properties": {}}},
    {"name": "build", "description": "Compile the program, or syntax-check it for interpreted languages.",
     "input_schema": {"type": "object", "additionalProperties": False, "properties": {}}},
    {"name": "run", "description": "Run the program with the given stdin. Returns stdout, stderr and the exit code.",
     "input_schema": {"type": "object", "additionalProperties": False, "required": ["stdin"],
                      "properties": {"stdin": {"type": "string"}}}},
    {"name": "submit", "description": "End the session and grade the workspace against the hidden tests. Call once.",
     "input_schema": {"type": "object", "additionalProperties": False, "properties": {}}},
]
