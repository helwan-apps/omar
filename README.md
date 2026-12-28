# Omar 0.0.1

**Omar is a lightweight text and code editor for everyday work.** It combines a straightforward text-editing experience with practical programming tools, without trying to become a heavyweight IDE.

Built in C with GTK 3 and GtkSourceView 4, Omar is designed around a simple idea: an editor should open quickly, stay comfortable to use, and help you get common tasks done without making you manage a large development environment.

Omar is not intended to compete feature-for-feature with large IDEs or editors such as VS Code. Its goal is different: provide a compact, responsive place to write and edit text, while including enough programming assistance to make small projects and routine coding work convenient.

## Philosophy

Omar follows a few practical principles:

- **Editing comes first.** It should work well as a general text editor, not require a programming project just to open and edit a file.
- **Useful programming support, not an IDE arms race.** Navigation, search, completion, language-server integration, terminal access and other tools are there to reduce friction in ordinary coding tasks.
- **Keep the experience approachable.** Common actions should be easy to discover and use; the editor should not force users into a complicated workflow.
- **Prefer a focused tool over feature inflation.** Omar does not need to reproduce every feature of a large IDE. It needs to do its chosen tasks reliably and efficiently.
- **Respect the user's environment.** Omar uses the system's existing compilers, interpreters, language servers and command-line tools rather than trying to replace them.

This makes Omar a practical alternative for users who want something more capable than a basic text editor, but do not need the size and complexity of a full IDE for their daily work.

## Launching

```sh
omar [FILE[:LINE] | FOLDER]...
omar +LINE FILE
```

Open a file, a folder, or a file at a specific line. Passing a folder opens it as a project folder.

## Text editing

- Tabs, line numbers, current-line highlighting, syntax highlighting for 170+ languages, auto-indentation and matching brackets.
- Light and dark themes, adjustable font and zoom (`Ctrl+=`, `Ctrl+-`, `Ctrl+0`).
- Search and replace (`Ctrl+F`, `Ctrl+H`, `F3`, `Shift+F3`) with case sensitivity, whole-word matching and regular expressions. Replacement supports `\1` back-references; Replace All is a single undo step.
- Encoding detection through uchardet. Supported encoding choices include Unicode, Western, Central European, Cyrillic, Greek, Turkish, Hebrew, Arabic, Baltic, Vietnamese, Thai, Japanese, Chinese and Korean.
- Preserves the encoding and line endings of an opened file when saving.
- Atomic file saving. If a file changes on disk while it is being edited, Omar asks before overwriting; if there are no local edits, it reloads the changed file.
- Automatic recovery snapshots for unsaved text, stored in `~/.cache/omar/recovery` every 15 seconds. Recovery is offered after a crash or power loss.
- Reopen closed tabs (`Ctrl+Shift+T`), Open Recent, Save All, word wrap, whitespace display, tab width and tabs/spaces settings.
- Selection and line tools: uppercase, lowercase, sort lines, remove duplicate lines, join lines, duplicate or delete lines, move lines, trim trailing spaces and comment lines using the language's comment marker.

## Programming workflow

Omar adds practical tools around the editor without requiring a separate IDE workflow:

- **Project folder view:** open a folder with `omar DIR` or *File → Open Folder* (`Ctrl+Shift+O`). The tree appears on the left and can be hidden with `F9`. Common generated and dependency directories such as `.git`, `node_modules` and `__pycache__` are excluded. Hidden files can be shown.
- **Go to File (`Ctrl+P`):** find files by typing part of a name or path. Shorter paths and filename matches are ranked first; Arabic filenames are supported.
- **Find in Files (`Ctrl+Shift+F`):** search project files with case and regular-expression options and an option to ignore Arabic diacritics. Binary files, files larger than 2 MB and clutter directories are skipped.
- **Auto-completion:** suggestions can use words from all open tabs; press `Ctrl+Space` to request completion.
- **Language servers:** Omar can use installed language servers for diagnostics, completion, hover information, references and rename operations. Availability and quality depend on the language server installed and configured on the system.
- **Integrated terminal and Git diff.**
- **Command palette**, split view (`F8`), minimap and spell checking (`F7`).
- **Debugging:** launch supported C, C++ and Python debugging workflows in the terminal with `Ctrl+F9`; the required external tools must be installed.
- **Custom tools:** executables placed in `~/.config/omar/tools/` can receive the current selection on standard input and return replacement text on standard output.
- **Project and file navigation:** recent files, tab switching with `Alt+1` through `Alt+9`, and `Ctrl+G` to go to a line.

### Running code

Omar relies on the compilers, interpreters and other tools installed on the user's system. It is an editor and a convenient interface to those tools, not a compiler or runtime distribution. Support for a particular language therefore depends on the relevant external tool being available and on the run command being configured where necessary.

### Language support

Syntax highlighting is provided through GtkSourceView language definitions. Omar includes definitions for more than 170 languages. Additional GtkSourceView `.lang` files can be placed in:

```text
~/.config/omar/language-specs/
```

Language-server features are separate from syntax highlighting: they require a suitable language server to be installed and available on the system.

## Arabic and international text

- Text input is designed to work with input methods such as IBus and Fcitx, including dead keys.
- Paragraph direction is handled independently, allowing right-to-left and left-to-right text in the same document.
- Completion keeps Arabic vowel marks within words.
- Arabic search can ignore tashkeel using the dedicated search option.
- The interface uses gettext. Translation contributors can start from `po/omar.pot`.

## Protected files

When a file is not writable by the current user, Omar indicates that it is read-only. The *Save as Administrator* option uses `nema-admin run cp` through polkit to copy a temporary file over the target while preserving the target's ownership and permissions. This integration is available when the required Nema Desktop component is installed. The administrator-edit option opens a separate editor with elevated privileges.

## Configuration

User settings are stored in:

```text
~/.config/omar/settings.ini
```

## Build and test

### Dependencies

The build uses GTK 3, GtkSourceView 4, uchardet, VTE, gspell and gettext development files.

```sh
make
make check
```

`make check` runs the project's unit and smart-feature tests. The end-to-end test script uses a virtual X server and `xdotool`:

```sh
sh tests/e2e.sh
```

The end-to-end suite exercises real editor windows and checks the files written by the editor. It covers encoding and line-ending round trips, file-and-line arguments, line operations, navigation, search, bracket pairing, indentation detection, completion, tab restoration, crash recovery and external file changes. The root-owned-file test uses a stand-in for `nema-admin`, rather than a real polkit authentication dialog.

## Known limitations and unverified areas

The following areas have not been fully verified in a real environment:

- The real polkit password dialog used by *Save as Administrator*; automated tests use a stand-in for `nema-admin`.
- A complete real Helwan desktop session, very large files and right-to-left menus in a fully Arabic desktop session.
- Diagnostics, hover, rename and references with real language servers. Results depend on the installed language server and its configuration.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
