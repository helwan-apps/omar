# Changelog

## 0.3.0

Renamed from Hel Edit to Omar (old settings and unsaved work are moved over). Encoding detection with uchardet, also in
Find in files. Bracket pairing no longer takes keys away from input methods. Completion handles combining marks.
Interface translations through gettext.

## 0.2.0

For programmers: project folder sidebar, Go to file (`Ctrl+P`, fuzzy), Find in files (`Ctrl+Shift+F`), word
auto-complete from every tab, auto-closing brackets and quotes, per-file indentation detection (Makefile/Go keep
tabs), selection tools (case, sort, unique, join, next occurrence), minimap, Open Recent, Save All, Reopen Closed Tab,
`Alt+1..9`. 91 unit checks, 31 end-to-end scenarios, clean under AddressSanitizer/UndefinedBehaviorSanitizer.

Found and fixed while testing: GtkSourceView does not recognise the names `Makefile`, `makefile` and `PKGBUILD`
(Makefiles got spaces): a name table covers them; its ready-made word completion offered nothing, so completion is our
own provider now; a double free in it, caught at once; the results panel of Find in files stayed invisible.

## 0.1.0

First version: tabs, syntax colouring, search and replace (also ignoring Arabic diacritics), encodings with a
status-bar menu, atomic saves, crash recovery, session restore, reload on external change, saving protected files with
administrator rights, `FILE:LINE`, line tools, themes, zoom, Arabic UI. 45 unit checks, 22 end-to-end scenarios,
clean under AddressSanitizer/UndefinedBehaviorSanitizer.

Found and fixed while testing: a Windows-1256 file of even length was taken for UTF-16 (UTF-16 is now chosen only by
its byte order mark); saving to the temporary file for an administrator save moved the document to that file.
