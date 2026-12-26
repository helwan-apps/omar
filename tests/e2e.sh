#!/bin/sh
# End-to-end tests of omar on a virtual X server: real windows, real key presses, real files.
# Usage: tests/e2e.sh [path-to-omar]        (needs Xvfb, xdotool)
HERE=$(cd "$(dirname "$0")/.." && pwd)
BIN=${1:-$HERE/omar}
T=$(mktemp -d /tmp/hel-e2e.XXXXXX)
D=97
pass=0; fail=0
trap 'kill $XPID 2>/dev/null; pkill -9 -f "^$BIN" 2>/dev/null; rm -rf "$T"' EXIT

rm -f /tmp/.X11-unix/X$D /tmp/.X$D-lock
Xvfb :$D -screen 0 1100x700x24 >/dev/null 2>&1 &
XPID=$!
sleep 1.5
export DISPLAY=:$D HOME=$T/home OMAR_NEW_INSTANCE=1 OMAR_CACHE=$T/cache OMAR_CONFIG=$T/config LANG=C.UTF-8 NO_AT_BRIDGE=1
mkdir -p "$HOME"

ok()   { pass=$((pass + 1)); echo "  ok    $1"; }
bad()  { fail=$((fail + 1)); echo "  FAIL  $1"; }
check() { if [ "$2" = "yes" ]; then ok "$1"; else bad "$1"; fi; }

start() {   # start [ENV=value ...] -- args...
    envs=""
    while [ "$1" != "--" ]; do envs="$envs $1"; shift; done
    shift
    env $envs "$BIN" "$@" >"$T/run.log" 2>&1 &
    PID=$!
    n=0
    while [ -z "$(xdotool search --onlyvisible --name 'Omar' 2>/dev/null)" ] && [ $n -lt 60 ]; do sleep 0.2; n=$((n + 1)); done
    sleep 0.6
}
stop() { kill $PID 2>/dev/null; wait $PID 2>/dev/null; sleep 0.3; }
key()  { xdotool key --clearmodifiers "$@"; sleep 0.25; }
typ()  { xdotool type --delay 40 "$1"; sleep 0.25; }
py()   { python3 -c "$1"; }

echo "save and round trips"
printf 'one\n' > "$T/a.txt"
start -- "$T/a.txt"
key ctrl+End; key Return; typ "two"; key ctrl+s; sleep 0.8
check "typed text is saved with a final newline" "$(py "print('yes' if open('$T/a.txt','rb').read()==b'one\ntwo\n' else 'no')")"
stop

py "open('$T/cp.txt','wb').write('مرحبا\n'.encode('cp1256'))"
start -- "$T/cp.txt"
key ctrl+End; typ "x"; key ctrl+s; sleep 0.8
check "a Windows-1256 file stays Windows-1256" "$(py "d=open('$T/cp.txt','rb').read(); print('yes' if d=='مرحباx\n'.encode('cp1256') else 'no')")"
stop

printf 'a\r\nb\r\n' > "$T/crlf.txt"
start -- "$T/crlf.txt"
key ctrl+End; typ "c"; key ctrl+s; sleep 0.8
check "CRLF line endings are kept" "$(py "print('yes' if open('$T/crlf.txt','rb').read()==b'a\r\nbc\r\n' else 'no')")"
stop

py "open('$T/u16.txt','wb').write('hello\n'.encode('utf-16'))"
start -- "$T/u16.txt"
key ctrl+End; typ "x"; key ctrl+s; sleep 0.8
check "a UTF-16 file stays UTF-16" "$(py "d=open('$T/u16.txt','rb').read(); print('yes' if d[:2] in (b'\xff\xfe',b'\xfe\xff') and d.decode('utf-16')=='hellox\n' else 'no')")"
stop

py "open('$T/ar.txt','w',encoding='utf-8').write('مرحبا بكم\nكِتَابٌ جميل\n')"
start -- "$T/ar.txt"
key ctrl+End; typ "!"; key ctrl+s; sleep 0.8
check "Arabic UTF-8 text is saved unchanged" "$(py "print('yes' if open('$T/ar.txt',encoding='utf-8').read()=='مرحبا بكم\nكِتَابٌ جميل!\n' else 'no')")"
stop

echo "new files and positions"
start -- "$T/new.txt"
typ "hi"; key ctrl+s; sleep 0.8
check "a file that does not exist yet is created on save" "$(py "import os; print('yes' if os.path.exists('$T/new.txt') and open('$T/new.txt').read()=='hi\n' else 'no')")"
stop

printf 'l1\nl2\nl3\nl4\n' > "$T/lines.txt"
start -- "$T/lines.txt:3"
typ "X"; key ctrl+s; sleep 0.8
check "FILE:LINE opens at that line" "$(py "print('yes' if open('$T/lines.txt').read()=='l1\nl2\nXl3\nl4\n' else 'no')")"
stop
start -- +2 "$T/lines.txt"
typ "Y"; key ctrl+s; sleep 0.8
check "+LINE FILE opens at that line" "$(py "print('yes' if open('$T/lines.txt').read()=='l1\nYl2\nXl3\nl4\n' else 'no')")"
stop

echo "editing commands"
printf 'a = 1\nb = 2\n' > "$T/c.py"
start -- "$T/c.py"
key ctrl+slash; key ctrl+s; sleep 0.8
check "Ctrl+/ comments the line (language comment character)" "$(py "print('yes' if open('$T/c.py').read()=='# a = 1\nb = 2\n' else 'no')")"
key ctrl+slash; key ctrl+s; sleep 0.8
check "Ctrl+/ again removes the comment" "$(py "print('yes' if open('$T/c.py').read()=='a = 1\nb = 2\n' else 'no')")"
key ctrl+Home; key ctrl+shift+d; key ctrl+s; sleep 0.8
check "Ctrl+Shift+D duplicates the line" "$(py "print('yes' if open('$T/c.py').read()=='a = 1\na = 1\nb = 2\n' else 'no')")"
key ctrl+Home; key ctrl+shift+k; key ctrl+s; sleep 0.8
check "Ctrl+Shift+K deletes the line" "$(py "print('yes' if open('$T/c.py').read()=='a = 1\nb = 2\n' else 'no')")"
stop

echo "developer features"
mkdir -p "$T/proj/src" "$T/proj/.git" "$T/proj/node_modules/x"
printf '#include <stdio.h>\nvoid util(void) { printf("util\\n"); }\n' > "$T/proj/src/util.c"
printf 'int main(void) { return 0; }\n' > "$T/proj/src/main.c"
echo 'util(void)' > "$T/proj/.git/config"; echo 'util(void)' > "$T/proj/node_modules/x/i.js"
start -- "$T/proj"
key ctrl+p; sleep 0.7; typ "util"; sleep 0.5; key Return; sleep 1.2
typ "Z"; key ctrl+s; sleep 0.8
check "Ctrl+P finds a file by part of its name and opens it" "$(py "print('yes' if open('$T/proj/src/util.c').read().startswith('Z#include') else 'no')")"
key ctrl+shift+f; sleep 0.9; typ "main(void)"; key Return; sleep 3
xdotool mousemove 300 472 click --repeat 2 --delay 120 1; sleep 1.3
typ "Q"; key ctrl+s; sleep 0.8
check "Find in files lists hits; a double click opens the file at that line" "$(py "print('yes' if open('$T/proj/src/main.c').read()=='Qint main(void) { return 0; }\n' else 'no')")"
key ctrl+shift+f; sleep 0.9; typ "util(void)"; key Return; sleep 3
xdotool mousemove 300 472 click --repeat 2 --delay 120 1; sleep 1.3
check "the search skips .git and node_modules (one hit, in src/util.c)" "$(py "print('yes' if 'Z#include' in open('$T/proj/src/util.c').read() else 'no')")"
stop

start -- "$T/pair.txt"
typ "f(a["; typ "]"; typ ")"; key ctrl+s; sleep 0.8
check "brackets close themselves and typing over the closer skips it" "$(py "print('yes' if open('$T/pair.txt').read()=='f(a[])\n' else 'no')")"
stop

printf 'function f() {\n  a();\n  if (b) {\n    c();\n  }\n}\n' > "$T/two.js"
start -- "$T/two.js"
key ctrl+Home; key Tab; key ctrl+s; sleep 0.8
check "a 2-space file is detected: Tab inserts 2 spaces" "$(py "print('yes' if open('$T/two.js').read().startswith('  function f()') else 'no')")"
stop
printf 'all:\n\tgcc a.c\n\tgcc b.c\n' > "$T/Makefile"
start -- "$T/Makefile"
key ctrl+Home; key Tab; key ctrl+s; sleep 0.8
check "a Makefile keeps real tabs" "$(py "print('yes' if open('$T/Makefile').read().startswith('\tall:') else 'no')")"
stop

printf 'def calculate_total(items):\n    pass\n\n' > "$T/comp.py"
start -- "$T/comp.py"
sleep 1; key ctrl+End; typ "x = calculate_t"; sleep 1.2; key Tab; sleep 0.5; key ctrl+s; sleep 0.8
check "typing a few letters offers words from the file; Tab completes" "$(py "print('yes' if open('$T/comp.py').read().rstrip().endswith('x = calculate_total') else 'no')")"
stop

printf 'foo bar foo\n' > "$T/occ.txt"
start -- "$T/occ.txt"
key ctrl+Home; key ctrl+d; key ctrl+d; typ "X"; key ctrl+s; sleep 0.8
check "Ctrl+D selects the word, then the next occurrence" "$(py "print('yes' if open('$T/occ.txt').read()=='foo bar X\n' else 'no')")"
stop

printf 'keep\n' > "$T/re.txt"
start -- "$T/re.txt"
key ctrl+w; sleep 0.8
key ctrl+shift+t; sleep 1.2
key ctrl+End; typ "R"; key ctrl+s; sleep 0.8
check "Ctrl+Shift+T reopens the closed tab" "$(py "print('yes' if open('$T/re.txt').read()=='keepR\n' else 'no')")"
stop

echo "safety"
printf 'start\n' > "$T/r.txt"
start OMAR_AUTOSAVE=1 -- "$T/r.txt"
key ctrl+End; typ "unsaved work"; sleep 3.5
pkill -9 -f "^$BIN" ; sleep 0.5
check "a crash leaves the file untouched" "$(py "print('yes' if open('$T/r.txt').read()=='start\n' else 'no')")"
check "and leaves a recovery copy" "$(ls "$T"/cache/recovery/*.txt >/dev/null 2>&1 && echo yes || echo no)"
start OMAR_RESTORE=yes --
sleep 1
key ctrl+s; sleep 0.8
check "the next start restores it and it saves" "$(py "print('yes' if 'unsaved work' in open('$T/r.txt').read() else 'no')")"
stop
check "recovery files are gone once saved" "$(ls "$T"/cache/recovery/*.txt >/dev/null 2>&1 && echo no || echo yes)"

printf 'keep\n' > "$T/d.txt"
start OMAR_AUTOSAVE=1 -- "$T/d.txt"
key ctrl+End; typ "oops"; sleep 3.5
pkill -9 -f "^$BIN" ; sleep 0.5
start OMAR_RESTORE=no --
sleep 1
stop
check "discarding removes the recovery copy" "$(ls "$T"/cache/recovery/*.meta >/dev/null 2>&1 && echo no || echo yes)"

printf 'old\n' > "$T/e1.txt"; printf 'other\n' > "$T/e2.txt"
start -- "$T/e1.txt" "$T/e2.txt"
sleep 1.3
printf 'changed outside\n' > "$T/e1.txt"
key alt+1; sleep 0.8                                  # back to the first tab (Alt+1)
key ctrl+End; typ "!"; key ctrl+s; sleep 0.8
check "a file changed on disk is reloaded, not overwritten" "$(py "print('yes' if open('$T/e1.txt').read()=='changed outside!\n' else 'no')")"
stop

echo "protected files (needs root and setpriv to play a normal user)"
if [ "$(id -u)" = 0 ] && command -v setpriv >/dev/null 2>&1; then
    mkdir -p "$T/prot" "$T/fake" "$T/out" "$T/u/home" "$T/u/cache" "$T/u/config"
    printf 'setting=1\n' > "$T/prot/etc.conf"
    cat > "$T/fake/nema-admin" <<EOS
#!/bin/sh
echo "\$@" > $T/out/args
cp "\$4" $T/out/copy
exit 0
EOS
    chmod 755 "$T" "$T/prot" "$T/fake"; chmod 777 "$T/out"; chmod +x "$T/fake/nema-admin"; chown -R 1000:1000 "$T/u"
    setpriv --reuid=1000 --regid=1000 --clear-groups env HOME="$T/u/home" OMAR_CACHE="$T/u/cache" OMAR_CONFIG="$T/u/config" PATH="$T/fake:/usr/bin:/bin" "$BIN" "$T/prot/etc.conf" >"$T/run.log" 2>&1 &
    PID=$!
    n=0; while [ -z "$(xdotool search --onlyvisible --name 'Omar' 2>/dev/null)" ] && [ $n -lt 60 ]; do sleep 0.2; n=$((n + 1)); done
    sleep 0.8
    key ctrl+End; key Return; typ "added=2"; key ctrl+s; sleep 1.2
    xdotool mousemove 570 358 click 1; sleep 2.5            # "Save as Administrator"
    check "the save is handed to nema-admin as: run cp -- TEMP FILE" "$(py "a=open('$T/out/args').read().split() if __import__('os').path.exists('$T/out/args') else []; print('yes' if a[:3]==['run','cp','--'] and a[4]=='$T/prot/etc.conf' else 'no')")"
    check "the temporary copy holds the edited text" "$(py "print('yes' if open('$T/out/copy').read()=='setting=1\nadded=2\n' else 'no')")"
    check "the temporary copy is removed afterwards" "$(ls "$T"/u/cache/tmp/* >/dev/null 2>&1 && echo no || echo yes)"
    check "the protected file is never written directly" "$(py "print('yes' if open('$T/prot/etc.conf').read()=='setting=1\n' else 'no')")"
    stop
else
    echo "  skip  (not root, or no setpriv)"
fi

echo
echo "$pass passed, $fail failed"
[ $fail -eq 0 ]
