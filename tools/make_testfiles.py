#!/usr/bin/env python3
# Makes placeholder text files full of awkward cases for the file manager, the editor and the reader.
# Usage: make_testfiles.py OUTFOLDER   (then copy the folder to the card, for example with tools/put_to_card.sh OUTFOLDER testfiles)
import os, sys, random
out = sys.argv[1] if len(sys.argv) > 1 else 'testfiles'
os.makedirs(out, exist_ok=True)
def w(name, data):
    if isinstance(data, str): data = data.encode('utf-8')
    with open(os.path.join(out, name), 'wb') as f: f.write(data)
random.seed(7)

w('00_README.txt', "These files are made by tools/make_testfiles.py. Each one is an awkward case for the file manager, the editor or the reader.\nOpen them with Enter to read, and with m then Edit text to edit.\n\nempty.txt, blank_lines.txt, ascii_all.txt, unicode_mix.txt, crlf.txt, mixed_endings.txt, no_final_newline.txt, tabs.txt,\nlong_line.txt, long_words.txt, many_lines.txt (3000 lines), control_chars.txt, invalid_utf8.txt, trailing_spaces.txt, big_400k.txt,\nbig_600k.txt (too big to edit), binary_nul.dat (refused by the editor), no_extension, names with spaces and long names,\nmd_tables.md, md_misc.md, data.csv, data.json, settings.ini.\n")
w('empty.txt', b'')
w('blank_lines.txt', "\n\n   \n\t\n\n\n")
w('ascii_all.txt', ''.join(chr(c) for c in range(32, 127)) + "\n" + ''.join(chr(c) for c in range(32, 127))[::-1] + "\n")
w('unicode_mix.txt',
  "Latin accents: café naïve façade über Ångström Łódź Øre\n"
  "Greek: Αθήνα Σωκράτης αβγδ\n"
  "Cyrillic: Москва Санкт-Петербург\n"
  "Box drawing: ┌─┬─┐ │ │ │ └─┴─┘ █▓▒░\n"
  "Math: ∑ √ ∞ ≠ ≤ ≥ ± × ÷ π\n"
  "Quotes and dashes: “smart” ‘single’ – en — em … ellipsis • bullet\n"
  "CJK (probably not in the font): 日本語 中文 한글\n"
  "Emoji (outside the first 65536, shown as ?): \U0001F600 \U0001F680 \U0001F4A9\n"
  "Combining marks: é à ô ñ (two characters each)\n"
  "Right to left: שלום مرحبا\n"
  "Zero width and odd spaces: a​b a b a b a b\n"
  "Last line has a euro € and a pound £ and a yen ¥\n")
w('crlf.txt', "line one\r\nline two\r\n\r\nline four after a blank\r\nlast line\r\n")
w('mixed_endings.txt', "unix line\nwindows line\r\nold mac line\rnext unix\n")
w('no_final_newline.txt', "this file has no newline at the end")
w('tabs.txt', "a\tb\tc\n\tindented with a tab\n        indented with eight spaces\n \t space then tab\nx\t\ty\t\tz\nname\tvalue\nlonger name\tvalue two\n")
w('long_line.txt', ("0123456789" * 500) + "\nshort line after the very long one\n")
w('long_words.txt', "supercalifragilisticexpialidocious " * 3 + "\n" + "A" * 120 + "\n" + "https://example.com/" + "a-very-long-path/" * 12 + "end\n" + "pneumonoultramicroscopicsilicovolcanoconiosis\n")
w('many_lines.txt', ''.join("Line %d of 3000\n" % i for i in range(1, 3001)))
w('control_chars.txt', "bell:\x07 backspace:\x08 formfeed:\x0c vtab:\x0b escape:\x1b delete:\x7f carriage:\r end\nnext line after control characters\n")
w('invalid_utf8.txt', b"good: caf\xc3\xa9\nbad lone byte: \xff\xfe end\nbad continuation: \xc3( end\ntruncated at the end: \xe2\x82")
w('trailing_spaces.txt', "trailing spaces   \nthree tabs\t\t\t\n   \nline with only spaces above\n")
w('binary_nul.dat', b"ab\x00cd\x00\x01\x02\x03binary")
lorem = "The quick brown fox jumps over the lazy dog. Pack my box with five dozen liquor jugs. How vexingly quick daft zebras jump! "
w('big_400k.txt', (lorem * 4000)[:400000].replace('. ', '.\n', 3000))
w('big_600k.txt', (lorem * 6000)[:600000])
w('no_extension', "A file with no extension. The editor opens it from the menu, the reader opens by extension only.\n")
w('name with spaces & (parens) #1.txt', "The name has spaces, an ampersand, parentheses and a hash.\n")
w('a_name_that_is_sixty_two_characters_long_exactly_for_the_list_x.txt', "Name length 62 characters.\n")
w('a_name_that_is_far_longer_than_sixty_three_characters_so_the_file_manager_list_has_to_skip_or_cut_it_off.txt', "Name over 63 characters, the Files list leaves it out.\n")
w('UPPER_CASE.TXT', "Upper case name and extension.\n")
w('settings.ini', "[display]\nfont=2\ntheme = dark\n; comment\n\n[wifi]\nssid=My Network\npassword=p@ss=word#1\n")
w('data.json', '{"name": "café", "list": [1, 2, 3, {"nested": true, "none": null}], "long": "%s", "quote": "a \\"quoted\\" word"}\n' % ("word " * 40))
w('data.csv', 'name,qty,note\n"Smith, John",3,"says ""hello"""\nPlain,10,\n"Multi\nline",1,x\néclair,2,€4.50\n')

w('md_tables.md', r'''# Tables

Plain paragraph before the table, then a blank line.

| Key | Does | Notes |
|---|:---:|--:|
| Esc | Opens the menu. With a selection it only clears the selection | 1 |
| Ctrl S | Save | 22 |
| `Ctrl Z` | **Undo**, redo with [Ctrl Y](http://example.com) | 333 |

A table right under a paragraph line
| a | b |
|---|---|
| 1 | 2 |

## Alignment

| Left | Center | Right |
|:-----|:------:|------:|
| a | b | c |
| long left text here | centered text | 12345.67 |

## Empty cells, missing cells and extra cells

| One | Two | Three |
|---|---|---|
| only one |
| | middle | |
| 1 | 2 | 3 | 4 extra | 5 extra |

## Escaped pipe and line breaks

| Expression | Meaning |
|---|---|
| `a \| b` | a or b |
| two<br>lines<br>in a cell | the cell wraps at the breaks |

## One column

| Notes |
|---|
| A single column table whose only cell is a long sentence that has to wrap more than once on a small screen. |

## A word longer than its column

| Name | Value |
|---|---|
| supercalifragilisticexpialidocious | 1 |
| https://example.com/a/very/long/address/that/cannot/break/on/a/space | 2 |

## Many columns

| A | B | C | D | E | F | G | H |
|--|--|--|--|--|--|--|--|
| 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
| alpha | beta | gamma | delta | epsilon | zeta | eta | theta |

## Unicode in cells

| Word | Text |
|---|---|
| café | “quoted” and — dashes |
| Αθήνα | Москва |

## Not a table

A line with a | pipe in it but no separator row under it.
Another line | with a pipe.

```
| inside | a code fence |
|---|---|
| stays | plain text |
```

## Header only and indented

| Only a header |
|---|

   | indented | table |
   |---|---|
   | x | y |

## A long table

| # | Name | Description |
|--:|---|---|
''' + ''.join("| %d | item %d | %s |\n" % (i, i, "short" if i % 3 else "a longer description that wraps in its column when the screen is narrow") for i in range(1, 41)) + "\nEnd of the tables file.\n")

w('md_misc.md', r'''# Heading one
## Heading two
### Heading three

Normal paragraph with **bold**, *italic*, `code`, ~~strike~~ and a [link](http://example.com).
A second line in the same paragraph, followed by a very long line without any markup that must wrap onto several rows on the small screen without breaking in the middle of words.

- bullet one
- bullet two
  - nested bullet
* star bullet

1. numbered one
2. numbered two

> a quote line

    four space indented code line

```
fenced code
    keeps its indent
```

---

Last line.
''')
print('made', len(os.listdir(out)), 'files in', out)
