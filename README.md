# Omar 0.0.1

The Helwan text and code editor. C, GTK3 and GtkSourceView 4; no Python, no Qt.

```
omar [FILE[:LINE] | FOLDER]...        omar +LINE FILE
```

## For programmers

- **Project folder**: `omar DIR` (or *File > Open Folder*, `Ctrl+Shift+O`) shows the folder as a tree on the left
  (`F9` hides it). Folders open when you need them; `.git`, `node_modules`, `__pycache__` are left out; hidden files are
  an option. Right-click: open, copy path, show in Nema Files. The folder is remembered.
- **Go to file** (`Ctrl+P`): type a few letters of a name (`mc` finds `src/main.c`); shorter paths and matches in the
  file name rank first; Arabic file names work.
- **Find in files** (`Ctrl+Shift+F`): case, regular expression, ignore Arabic diacritics; skips binary files, files over
  2 MB and the clutter folders; results appear under the tabs, a double click opens the file at that line.
- **Auto-complete**: words from every open tab, as you type (`Ctrl+Space` asks for it).
- **Brackets and quotes**: `(` `[` `{` and, in code, quotes close themselves; typing the closer steps over it; Backspace
  removes both; with text selected they wrap it. Apostrophes in plain text are left alone.
- **Indentation**: each file is checked when opened (tabs or spaces, 2/4/8): Tab and auto-indent then follow the file.
  Makefiles and Go files always use real tabs. Change it per file from the status bar.
- **Selection tools** (*Edit > Selection*): uppercase, lowercase, sort lines, remove duplicate lines, join lines;
  `Ctrl+D` selects the word and then its next occurrence; `Ctrl+Shift+D/K` duplicate/delete a line; `Ctrl+/` comments.
- **Also**: minimap, *Open Recent*, *Save All*, *Reopen Closed Tab* (`Ctrl+Shift+T`), `Alt+1`..`Alt+9` to switch tabs.

## What it does

- **Tabs**, syntax colouring (170+ languages), line numbers, current-line highlight, auto-indent, matching brackets,
  light and dark themes, zoom (`Ctrl+=` `Ctrl+-` `Ctrl+0`), a font of your choice. Opening a file that is already open
  just shows its tab; drag files onto the window to open them.
- **All languages**: typed characters reach the input method (IBus, Fcitx, dead keys) first; every paragraph takes its
  own direction; completion keeps vowel marks inside words. The *أً* search button still ignores Arabic tashkeel.
  The interface uses gettext: start from `po/omar.pot` to translate it.
- **Search and replace** (`Ctrl+F`, `Ctrl+H`, `F3`, `Shift+F3`): case, whole word, regular expression (with `\1`
  back-references), a "3 of 12" counter, everything highlighted. `Replace all` is one undo step.
- **Encodings**: detected with uchardet; Unicode, Western, Central European, Cyrillic, Greek, Turkish, Hebrew, Arabic,
  Baltic, Vietnamese, Thai, Japanese, Chinese and Korean can be picked from the status bar. A file is saved in the
  encoding and line endings it was opened in.
- **Safe saving**: the file is replaced atomically. If it changed on disk meanwhile you are asked before overwriting;
  if it changes on disk and you have no edits it is reloaded by itself.
- **Recovery**: unsaved text is kept in `~/.cache/omar/recovery` every 15 seconds and offered back after a crash
  or a power cut. Open tabs come back when you start without arguments.
- **Protected files**: a file you may not write shows "This file is read-only for you". Saving it asks to *Save as
  Administrator*: the text is written to a temporary file as you, then `nema-admin run cp` (pkexec) copies it over the
  target, which keeps its owner and permissions. Without Nema Desktop the option does not appear. "Edit as
  Administrator" in the notice opens a second root editor instead.
- **Editing**: `Ctrl+/` comments lines with the language's own comment mark, `Ctrl+Shift+D` duplicates a line,
  `Ctrl+Shift+K` deletes it, `Alt+Up/Down` moves it, "Trim trailing spaces", `Ctrl+G` goes to a line, tab width,
  spaces or tabs, show whitespace, word wrap.

Settings are in `~/.config/omar/settings.ini`.

To add a language, put its GtkSourceView `.lang` file in `~/.config/omar/language-specs/`.

## Build and test

```
make            # needs gtk3, gtksourceview4, uchardet, gettext
make check      # 91 unit checks: Arabic search, fuzzy names, indentation, line tools, brackets, grep
sh tests/e2e.sh # real windows on a virtual X server (Xvfb, xdotool)
```

`tests/e2e.sh` (31 scenarios) types into the real editor and checks the files it writes: round trips for UTF-8,
Windows-1256, UTF-16 and CRLF files, `FILE:LINE`, comment/duplicate/delete line, Go to file, Find in files, bracket
pairs, indentation detection, completion, `Ctrl+D`, reopen tab, crash recovery (kill -9, restart, restore), external
changes, and saving a root-owned file as a normal user (with a stand-in for `nema-admin`).
The suite also passes on a build with AddressSanitizer and UndefinedBehaviorSanitizer.

## Not yet verified

- The real polkit password window for *Save as Administrator* (tests use a stand-in for `nema-admin`).
- A real Helwan desktop session; very large files; right-to-left menus in a full Arabic session.
- Diagnostics, hover, rename and references against real language servers.

## Also included

Spell checking (`F7`), split view (`F8`), terminal, Git diff, command palette, language servers (errors, completion, `F12`,
`Shift+F12` references, `F2` rename, `Ctrl+I` information), file operations in the tree, Replace in files (`Ctrl+Shift+H`),
`.editorconfig`, debugging C/C++/Python in the terminal (`Ctrl+F9`), and tools: executables in `~/.config/omar/tools/`
that read the selection on stdin and print its replacement.

## License

GPL-3.0, see `LICENSE`.
