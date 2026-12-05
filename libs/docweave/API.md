# docweave

docweave stores named documents. A document is a tree of nodes: sections,
paragraphs, lists, tables and the inline spans that hold their text. You
make new content with a builder, which checks the nesting rules as you go,
and you read and edit saved documents through node ids.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call, builder calls included, counts as one call and is
saved before it returns.

## Names and values

- A document name is 1 to 16 characters from `a-z`, `0-9` and `_`.
- A text (a section title or a span's text) is 1 to 64 characters from space
  to `~` (ASCII 32 to 126). Spaces count, leading and trailing ones too.
- An attribute key is 1 to 16 characters from `a-z`, `0-9`, `_` and `-`; an
  attribute value is 1 to 32 characters from `a-z`, `0-9`, `_`, `.`, `:` and
  `-`. A node holds at most 8 attributes.
- A style is one of `plain`, `bold`, `italic` and `code`.
- A node id is a positive integer, unique within its document. A document
  numbers its nodes from its own counter, which only grows: ids are never
  reused, and a copied document keeps its ids and its counter.

## Nodes and nesting

Every node has a kind, a parent (0 for the root) and its children in order.

| kind      | holds                          | may sit in               |
|-----------|--------------------------------|--------------------------|
| `root`    | blocks                         | nothing: one per document |
| `section` | a title, then blocks           | `root`, `section`        |
| `para`    | spans                          | `root`, `section`        |
| `list`    | items; ordered or bullet       | `root`, `section`        |
| `item`    | spans                          | `list`                   |
| `table`   | rows; a column count, 1 to 8   | `root`, `section`        |
| `row`     | exactly as many cells as its table has columns | `table` |
| `cell`    | spans                          | `row`                    |
| `span`    | a style and a text             | `para`, `item`, `cell`   |

Blocks are sections, paragraphs, lists and tables. Anything that would break
these rules fails with `nesting`, and so does asking a node for something its
kind does not have.

## Rendering

The rendering of a node is a pinned plain text, one line per entry below,
each line ending in a newline; an empty rendering is the empty string.

- A span renders its text, wrapped by its style: `*text*` for bold,
  `_text_` for italic, `` `text` `` for code, bare for plain. The inline text
  of a paragraph, item or cell is its spans' renderings joined.
- A section renders a heading line, `#` repeated once per section from the
  root down to it inclusive, a space and the title.
- A paragraph renders its inline text as one line.
- A list renders one line per item: `- ` and the inline text for a bullet
  list, or the item's position from 1, `. ` and the inline text for an
  ordered one.
- A table renders one line per row: `|`, then for each cell a space, the
  cell's inline text, a space and `|`.
- The root, a section, a paragraph, a list and a table render as a sequence
  of blocks: a section's block is its heading line, followed by the blocks of
  its children; a paragraph, list or table is one block of its lines. Blocks
  are separated by one empty line. A paragraph with no spans, a list with no
  items and a table with no rows render nothing and add no empty line.
- An item renders its one line (numbered by its position), a row its line,
  a cell and a span their inline text on one line.

## Builders

@@dw_begin starts a builder for a new document; @@dw_graft starts one that
inserts new nodes into a saved document. A builder keeps a stack of open
nodes, starting with its base: the new root, or the node it grafts into.
Opening a node puts it inside the innermost open node and pushes it; closing
pops it. Nothing is saved until @@dw_commit: @@dw_abandon throws the
builder's work away and leaves nothing behind.

While a builder is open, its document name is locked: every call that would
write that document, or create a document of that name, fails with
`conflict`. Reading a saved document is never locked. @@dw_commit and
@@dw_abandon close the builder; every later call on a closed builder fails
with `invalid`.

Checks on every builder call run in this order: a closed builder fails with
`invalid`; a broken builder (see Failures) fails with `broken`; a malformed
argument fails with `invalid`; then nesting, which fails with `nesting` and
changes nothing; then the call's own work. A failed builder call leaves the
builder open.

## Failures

A store can be set to fail on purpose; the tests use this to check recovery.

- Some node creations fail with `broken`: the store names them by their
  number, counting every node that builders try to create in this run, in
  order, from 1 (a call that fails a check before creating counts nothing).
  A `broken` failure breaks the builder: every later call on it except
  @@dw_abandon fails with `broken`. Abandon it and build again.
- Some commits fail with `busy`, named by their number, counting commit
  attempts that pass every other check, from 1. A `busy` commit changes
  nothing and the builder stays open, so the commit can be tried again.

## Errors

`invalid`, `not_found`, `conflict`, `nesting`, `broken`, `busy`. Messages are
for people; programs should branch on the kind only.

Checks on every client call run in this order: a malformed argument (name,
text, key, value, style, limit or column count) fails with `invalid`; then a
missing document fails with `not_found`; then, for a call that writes, a
locked document fails with `conflict`; then a node id that is not in the
document fails with `not_found`; then the function's own checks.

## Store functions

### @@dw_docs(«after, limit»)

Up to `limit` document names that sort after `after` (bytewise; empty means
from the start), ascending. `limit` must be 1 to 50; `after` is not checked.

### @@dw_exists(«doc»)

Whether a document exists.

### @@dw_drop(«doc»)

Deletes a document. Writes.

### @@dw_copy(«src, dst»)

Copies document `src` to a new document `dst`, ids and counter included.
Fails with `conflict` if `dst` exists or is locked. Writes `dst` only.

### @@dw_rename(«src, dst»)

Renames a document. Writes both names: fails with `conflict` if either is
locked or `dst` exists.

### @@dw_size(«doc»)

The number of nodes in a document, root included.

### @@dw_render(«doc, node»)

The rendering of a node, as described above.

## Builder functions

@@dw_begin, @@dw_graft and @@dw_build are client functions. The rest are
called on a builder (in C, functions that take the builder handle in place
of the client); where the language allows, they return the builder so calls
can be chained.

### @@dw_begin(«doc»)

Returns a builder for a new document whose root is node 1. Fails with
`conflict` if the document exists or the name is locked. The document is
created by @@dw_commit.

### @@dw_graft(«doc, parent, index»)

Returns a builder whose base is node `parent` of a saved document. The nodes
the builder makes directly in its base are inserted among the parent's
children from position `index` on (0 is first), in the order made; `index`
-1 appends them. Fails with `nesting` if the parent is a span, then with
`invalid` unless `index` is -1 or 0 to the parent's child count. The other
nodes and their ids are taken from the document's counter in the order made.

### @@dw_build(«doc, plan»)

Starts a builder for a new document as @@dw_begin does, runs `plan` with it,
and commits when the plan succeeds. When the plan fails, or the commit does,
the builder is abandoned and @@dw_build fails the same way. Returns what the
commit returns. The begin, commit and abandon inside it are not counted;
the plan's calls are.

A plan is the language's native callback taking the builder. It fails the
way the language's library calls fail: Python, JavaScript and C++ throw; Lua
raises an error or returns nil or false with a message; Go and Rust return an
error (`error`, `Result<(), Error>`); C returns a failure status from a
`docweave_plan` function pointer called with the `ctx` given to the build.
@@dw_build then fails with that same failure.

### @@dw_commit()

Saves the builder's work and closes it. Returns the number of nodes the
builder made (a new document's root is not counted). Fails with `nesting`
while any node other than the base is open, then with `busy` when the store
says so.

### @@dw_abandon()

Throws the builder's work away and closes it. Allowed on a broken builder.

### @@dw_open_section(«title»)

Opens a section with this title.

### @@dw_close_section()

Closes the innermost open node, which must be a section. The other closers
work alike for their kinds.

### @@dw_open_para()

Opens an empty paragraph.

### @@dw_close_para()

### @@dw_open_list(«ordered»)

Opens a list: ordered when `ordered` is true, else bullet.

### @@dw_close_list()

### @@dw_open_item()

### @@dw_close_item()

### @@dw_open_table(«columns»)

Opens a table with 1 to 8 columns; any other count fails with `invalid`.

### @@dw_close_table()

### @@dw_open_row()

### @@dw_close_row()

Fails with `nesting` unless the row has as many cells as its table has
columns.

### @@dw_open_cell()

Fails with `nesting` if the row already has as many cells as its table has
columns.

### @@dw_close_cell()

### @@dw_plain(«text»)

Adds a plain span to the innermost open node.

### @@dw_styled(«text, style»)

Adds a span with this style.

### @@dw_para(«text»)

Adds a whole paragraph holding one plain span: two nodes, the paragraph
first.

### @@dw_item(«text»)

Adds a whole item holding one plain span.

### @@dw_cell(«text»)

Adds a whole cell holding one plain span.

### @@dw_attr(«key, value»)

Sets an attribute on the innermost open node. In a builder from @@dw_begin
that may be the new root; in one from @@dw_graft the base is not the
builder's to change, so it fails with `nesting` when nothing else is open.
Fails with `invalid` if the node already has 8 attributes and not this key.

### @@dw_last_id()

The id of the last node this builder made, 0 before the first.

## Node functions

### @@dw_root(«doc»)

The id of the root.

### @@dw_parent(«doc, node»)

The id of the node's parent, 0 for the root.

### @@dw_children(«doc, node»)

The ids of the node's children, in order.

### @@dw_kind(«doc, node»)

The node's kind.

### @@dw_text_of(«doc, node»)

A section's title or a span's text.

### @@dw_style_of(«doc, node»)

A span's style.

### @@dw_walk(«doc, after, limit»)

Up to `limit` nodes in document order (each node before its children,
children in order) that come after node `after`, or from the root when
`after` is 0, as steps of id, depth (0 for the root) and kind. `limit` must
be 1 to 50.

### @@dw_find(«doc, key, value»)

The ids of the nodes whose attribute `key` is `value`, in document order.

### @@dw_get_attr(«doc, node, key»)

The node's value for `key`. Fails with `not_found` if it has none.

### @@dw_attrs(«doc, node»)

The node's attributes as key and value pairs, by ascending key.

## Edit functions

These all write.

### @@dw_set_attr(«doc, node, key, value»)

Sets an attribute. Fails with `invalid` if the node already has 8 attributes
and not this key.

### @@dw_del_attr(«doc, node, key»)

Removes an attribute. Fails with `not_found` if the node has none by that
key.

### @@dw_set_text(«doc, node, text»)

Sets a section's title or a span's text. For a paragraph, item or cell, its
spans are replaced by one new plain span with this text.

### @@dw_restyle(«doc, node, style»)

Sets a span's style.

### @@dw_insert_para(«doc, parent, index, text»)

Inserts a paragraph holding one plain span at position `index` of the
parent's children (-1 appends) and returns the paragraph's id. Fails with
`nesting` unless the parent may hold a paragraph, then with `invalid` unless
`index` is -1 or 0 to the parent's child count.

### @@dw_delete(«doc, node»)

Deletes the node and everything in it; returns how many nodes went. Fails
with `nesting` for the root and for a cell.

### @@dw_move(«doc, node, parent, index»)

Moves the node, with everything in it, to position `index` among the new
parent's children, counted with the node already taken out (-1 appends).
Fails with `nesting` for the root, for a cell, when the parent is the node
or inside it, when the parent may not hold the node's kind, and for a row
moving to a table with a different column count; then with `invalid` unless
`index` is -1 or 0 to that child count.
