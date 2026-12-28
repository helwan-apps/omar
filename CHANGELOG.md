# Changelog

## 0.0.1

Tree file operations, Replace in files, .editorconfig, LSP diagnostics, hover, rename and references,
debugging, user tools, own icon, GPL-3.0.

Light/Dark now covers the whole window, the terminal, the split view and the Git diff. Terminal font size (Tools menu,
Ctrl +/-/0 or Ctrl+wheel in the terminal). More languages (`data/language-specs`) and many more in Run File. Help is
at the far end of the menu bar. F5 saves and runs, also from the terminal. Terminal font size with Ctrl+Alt+=/-/0,
copy and paste in the terminal with Ctrl+Shift+C/V, a list of keyboard shortcuts (F1).
Code menu: go to definition (F12) and completion from language servers, folding by indentation, and F5 runs the
project (`cargo run`, `npm start`, `make` ... or the line in `.omar-run`); Shift+F5 runs only the file.
Ctrl+Enter runs too, and the right Alt (AltGr) works for the terminal font size.

### Earlier work

Renamed from Hel Edit to Omar (old settings and unsaved work are moved over). Encoding detection with uchardet, also in
Find in files. Bracket pairing no longer takes keys away from input methods. Completion handles combining marks.
Interface translations through gettext.

### Developer features

For programmers: project folder sidebar, Go to file (`Ctrl+P`, fuzzy), Find in files (`Ctrl+Shift+F`), word
auto-complete from every tab, auto-closing brackets and quotes, per-file indentation detection (Makefile/Go keep
tabs), selection tools (case, sort, unique, join, next occurrence), minimap, Open Recent, Save All, Reopen Closed Tab,
`Alt+1..9`. 91 unit checks, 31 end-to-end scenarios, clean under AddressSanitizer/UndefinedBehaviorSanitizer.

Found and fixed while testing: GtkSourceView does not recognise the names `Makefile`, `makefile` and `PKGBUILD`
(Makefiles got spaces): a name table covers them; its ready-made word completion offered nothing, so completion is our
own provider now; a double free in it, caught at once; the results panel of Find in files stayed invisible.

### First version

First version: tabs, syntax colouring, search and replace (also ignoring Arabic diacritics), encodings with a
status-bar menu, atomic saves, crash recovery, session restore, reload on external change, saving protected files with
administrator rights, `FILE:LINE`, line tools, themes, zoom, Arabic UI. 45 unit checks, 22 end-to-end scenarios,
clean under AddressSanitizer/UndefinedBehaviorSanitizer.

Found and fixed while testing: a Windows-1256 file of even length was taken for UTF-16 (UTF-16 is now chosen only by
its byte order mark); saving to the temporary file for an administrator save moved the document to that file.
