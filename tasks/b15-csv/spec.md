# CSV parser and canonical writer

Parse a CSV document with RFC 4180-style quoting and write it back out in canonical form, or report its first error with its exact position.

CSV libraries and modules (such as Python's `csv`, Go's `encoding/csv`, or any third-party CSV parser) are not allowed.

## Format

The input is a sequence of bytes: UTF-8 text that may contain any characters except NUL, including CR (byte 13) and LF (byte 10). It always ends with LF. The document is a sequence of **records**; each record is one or more **fields** separated by commas and ends with a **line break**, which is LF or the two bytes CR LF. Parsing ends when the input ends right after a line break.

Each field is one of:

- **Quoted:** it starts with `"` at the very start of the field. Its value is every byte up to the closing `"`, where each pair `""` stands for one `"`. Inside the quotes every byte is data, including commas, CR and LF. After the closing quote the next bytes must be a comma or a line break.
- **Unquoted:** any other field. Its value is every byte up to the next comma or line break, as is: spaces and tabs are data, never trimmed. An unquoted field may be empty.

So an empty line is a record with one empty field, and the line break that ends the input ends the last record; it does not start another one.

Every record must have the same number of fields as the first record.

## Errors

Read the input from start to end and report the first error met:

- `quote in unquoted field`: a `"` inside an unquoted field (anywhere but at the field's start). Position: that `"`.
- `expected comma or line break after closing quote`: the byte after a closing quote is not a comma, LF, or CR followed by LF. Position: that byte.
- `unterminated quoted field`: the input ends inside a quoted field. Position: its opening quote.
- `bare CR`: a CR outside quotes that is not followed by LF. Position: that CR.
- `expected N fields, found M`: a record does not have `N` fields, where `N` is the number of fields of the first record. This is checked when the record's line break is read, after all its fields. Position: the record's first byte.

A position is a line and a column, both counted from 1, in bytes: the line is 1 plus the number of LF bytes before the position (LF bytes inside quoted fields count), and the column is 1 plus the number of bytes between the last LF before the position (or the start of the input) and the position. CR bytes and every byte of a multi-byte UTF-8 character count as one column each.

## Input

The CSV document, up to 1 MB.

## Output

If the document has an error, the single line `error at line L, column C: MESSAGE`.

Otherwise, the canonical form of the document: each record on its own line, ending with LF; its fields in order, separated by commas. A field is written as a quoted field (surrounded by `"`, each `"` in it doubled) if it contains a comma, `"`, CR or LF, or if it is empty and is the only field of its record; otherwise it is written as is. Line breaks inside quoted fields are kept byte for byte.

## Examples

### Example 1

Input:
```
name,age,city
"Smith, John",42,"New
York"
"Jane",,"says ""hi"""
```

Output:
```
name,age,city
"Smith, John",42,"New
York"
Jane,,"says ""hi"""
```

### Example 2

Input:
```
only

""
last
```

Output:
```
only
""
""
last
```

### Example 3

Input:
```
id,note
1,"ok"
"Zoë","bad" ,x
3,fine
```

Output:
```
error at line 3, column 13: expected comma or line break after closing quote
```
