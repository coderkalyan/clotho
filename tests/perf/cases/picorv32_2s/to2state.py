#!/usr/bin/env python3
"""Rewrite Verilog/SystemVerilog sources into an all-2-state twin.

The *_2s cases use this to measure what 4-state values cost on otherwise identical logic.
Every net and variable becomes `bit`:

  reg, logic             -> bit
  integer                -> int
  input/output [wire]    -> input/output bit        (ports become bit variables)
  wire [3:0] x = e;      -> bit [3:0] x; assign x = e;
                            (on a variable, `= e` would be a one-time initializer, not the
                            continuous assignment a net declaration assignment is)

Comments and string literals are left alone and no line break is added or removed, so line
numbers, and patches written against the output, keep their meaning. What it does not
convert is an error, not a silent skip, wherever that is cheap to see: a `wire` statement it
cannot parse, a `//` comment inside a wire initializer (the added `;` would land in it), a
leftover 4-state keyword (wire, reg, logic, integer, inout, tri*, wand, wor, supply*,
uwire), or a function return type left implicit (`function [7:0] f;`). Not handled, because
no converted design needs it: implicit nets, `time`, and the Verilog-2001 split declaration
(`output y; reg y;`, which becomes a redeclaration the tools reject).

usage: to2state.py SRC DST [SRC DST ...]
  SRC a file       DST is the converted file
  SRC a directory  DST is a mirror of it: *.v and *.sv converted, other files copied
"""
import os
import re
import shutil
import sys

# Comments and string literals; mask() blanks them so the patterns below only see code.
SKIP = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.S)
NOT_NEWLINE = re.compile(r'[^\n]')
BRACKETS = re.compile(r'[;()\[\]{}]')
SEPARATORS = re.compile(r'[,()\[\]{}]')

PACKED = r'((?:\[[^\]]*\]\s*)*)'
WIRE = re.compile(r'^([ \t]*(?:`\w+[ \t]+)*)wire\b', re.M)  # statement start, maybe after a macro
HEAD = re.compile(r'\s*(signed\s+|unsigned\s+)?' + PACKED)
DECL = re.compile(r'\s*(\\\S+\s|[A-Za-z_][\w$]*)\s*' + PACKED + r'(?:=(.*))?$', re.S)

NOT_4_STATE = r'(?:var|bit|int|byte|shortint|longint|time|real|realtime|string)'
TOKENS = (  # applied in order, to code only
    (re.compile(r'\b(input|output)\s+wire\b'), r'\1'),
    (re.compile(r'\b(?:reg|logic)\b'), 'bit'),
    (re.compile(r'\binteger\b'), 'int'),
    (re.compile(r'\b(input|output)\b(?!\s+' + NOT_4_STATE + r'\b)'), r'\1 bit'),
)
LEFTOVER = re.compile(
    r'\b(wire|reg|logic|integer|inout|tri[01]?|triand|trior|trireg|wand|wor|supply[01]|uwire)\b')
IMPLICIT_FUNCTION = re.compile(
    r'\bfunction\s+(?:(?:automatic|static)\s+)?(?:\[|(?:signed|unsigned)\b|(?!new\b)[A-Za-z_]\w*\s*[;(])')


def mask(text):
    """text with comments and string literals blanked: same length, same line breaks."""
    return SKIP.sub(lambda m: NOT_NEWLINE.sub(' ', m.group()), text)


def sub_code(rx, repl, text):
    """rx.sub on the code of text only."""
    out, pos = [], 0
    for m in rx.finditer(mask(text)):
        out += [text[pos:m.start()], m.expand(repl)]
        pos = m.end()
    out.append(text[pos:])
    return ''.join(out)


def stmt_end(mtext, i):
    """Index just past the ';' that ends the statement whose body starts at i."""
    depth = 0
    for m in BRACKETS.finditer(mtext, i):
        c = m.group()
        if c == ';' and depth == 0:
            return m.end()
        depth += (c in '([{') - (c in ')]}')
    raise ValueError('unterminated statement')


def split_top(mtext, a, b):
    """(start, end) of each comma-separated part of mtext[a:b]; commas inside brackets stay."""
    parts, depth, start = [], 0, a
    for m in SEPARATORS.finditer(mtext, a, b):
        c = m.group()
        if c == ',' and depth == 0:
            parts.append((start, m.start()))
            start = m.end()
        else:
            depth += (c in '([{') - (c in ')]}')
    return parts + [(start, b)]


def convert_wires(text):
    """`wire [R] a, b = e;` -> `bit [R] a, b; assign b = e;`, keeping the statement's lines.

    The declarators stay as written (comments and line breaks between them included) with each
    initializer cut out; the initializers follow as assigns, verbatim.
    """
    mtext = mask(text)
    out, pos = [], 0
    for m in WIRE.finditer(mtext):
        if m.start() < pos:
            continue
        end = stmt_end(mtext, m.end())
        head = HEAD.match(mtext, m.end())
        decls, assigns = [], []
        for a, b in split_top(mtext, head.end(), end - 1):
            d = DECL.match(mtext, a, b)
            if not d:
                raise ValueError(f'cannot parse the wire declaration: {text[m.start():end][:80]!r}')
            if d.group(3) is None:
                decls.append(text[a:b])
                continue
            init = text[d.start(3):b]
            if '//' in init:
                raise ValueError(f'line comment inside a wire initializer: {init.strip()[:60]!r}')
            decls.append(text[a:d.start(3) - 1])  # up to the `=`
            assigns.append(f' assign {text[d.start(1):d.end(1)]} ={init};')
        out += [text[pos:m.start()], m.group(1), 'bit', text[m.end():head.end()], ','.join(decls), ';', *assigns]
        pos = end
    out.append(text[pos:])
    return ''.join(out)


def convert(text):
    converted = convert_wires(text)
    for rx, repl in TOKENS:
        converted = sub_code(rx, repl, converted)
    code = mask(converted)
    for rx, what in ((LEFTOVER, 'not converted'), (IMPLICIT_FUNCTION, 'implicit 4-state return type')):
        m = rx.search(code)
        if m:
            raise ValueError(f'line {converted.count(chr(10), 0, m.start()) + 1}: `{m.group().strip()}` {what}')
    if converted.count('\n') != text.count('\n'):
        raise ValueError('internal error: the line count changed')
    return converted


def convert_file(src, dst):
    try:
        with open(src, encoding='latin-1', newline='') as f:  # byte-transparent
            text = convert(f.read())
    except ValueError as e:
        sys.exit(f'to2state: {src}: {e}')
    with open(dst, 'w', encoding='latin-1', newline='') as f:
        f.write(text)


def convert_path(src, dst):
    if not os.path.isdir(src):
        convert_file(src, dst)
        return
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(src, dst, symlinks=True)
    for root, _, files in os.walk(dst):
        for name in files:
            path = os.path.join(root, name)
            if name.endswith(('.v', '.sv')) and not os.path.islink(path):
                convert_file(path, path)


if __name__ == '__main__':
    args = sys.argv[1:]
    if not args or len(args) % 2:
        sys.exit(__doc__)
    for src, dst in zip(args[::2], args[1::2]):
        convert_path(src, dst)
