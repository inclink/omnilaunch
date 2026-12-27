#!/bin/bash
# The whole module twice on this PC, each in a network of its own (needs root):
# sends without pairing (Receive on), chooses between several, pairs them with
# a code and sends a game and a ROM with the link cut, a game in front, a refusal
# and a cancellation. Only ncm is not the console's (Games.hpp here).
set -e
cd "$(dirname "$0")/../.."
W=$(mktemp -d); SRC=$W/src; mkdir -p "$SRC" "$W/a" "$W/b" "$W/c"
cp projects/share/src/* "$SRC"; rm "$SRC/Games.cpp"; cp tools/share_e2e/Games.hpp tools/share_e2e/switch.h tools/share_e2e/limit.cpp "$SRC"
WRAP="-Wl,--wrap=socket,--wrap=accept,--wrap=close"; export TCP_MOST=2 # as a console (limit.cpp)
echo "extern \"C\" { char *fake_heap_start, *fake_heap_end; }" > "$SRC/heap.cpp"
g++ -std=gnu++20 -g -O1 -w -fsanitize=address,undefined -I"$SRC" "$SRC"/*.cpp $WRAP -lcrypto -o "$W/share"
NA=prisma-a NB=prisma-b NC=prisma-c BR=prisma-r
clean() { kill $(jobs -p) 2>/dev/null || true; ip netns del $NA 2>/dev/null || true; ip netns del $NB 2>/dev/null || true; ip netns del $NC 2>/dev/null || true; ip netns del $BR 2>/dev/null || true; rm -rf "$W"; }
trap clean EXIT
ip netns add $BR; ip -n $BR link add br0 type bridge; ip -n $BR link set br0 up
for x in "$NA va" "$NB vb" "$NC vc"; do set -- $x
  ip netns add $1; ip link add $2 netns $1 type veth peer name p$2 netns $BR; ip -n $BR link set p$2 master br0; ip -n $BR link set p$2 up; done
for x in "$NA va 10.9.0.1" "$NB vb 10.9.0.2" "$NC vc 10.9.0.3"; do set -- $x
  ip -n $1 addr add $3/24 brd + dev $2; ip -n $1 link set $2 up; ip -n $1 link set lo up; ip -n $1 route add default dev $2; done
D=sdmc:/config/OmniLaunch/share
run() { (cd "$W/$1"; mkdir -p $D; exec ip netns exec $2 env NICK=$3 IP=$4 "$W/share") & }
run a $NA Sala 10.9.0.1; run b $NB Cuarto 10.9.0.2
val() { grep -m1 "^$2=" "$W/$1/$D/status.txt" 2>/dev/null | cut -d= -f2-; }
cmd() { echo "$2" > "$W/$1/$D/c"; mv "$W/$1/$D/c" "$W/$1/$D/command.txt"; }
wait_for() { for i in $(seq 1 ${4:-150}); do [[ "$(val $1 $2)" == $3 ]] && return 0; sleep 0.2; done; echo "FAILED: $1 $2=$(val $1 $2), wanted $3"; cat "$W"/{a,b}/$D/{status,log}.txt; exit 1; }
raw() { printf "$1" > "$W/a/$D/job.txt"; cmd a send; }
near() { grep "^near=.* $1\$" "$W/a/$D/status.txt" 2>/dev/null | cut -d= -f2 | cut -d' ' -f1; }
pick() { for i in $(seq 1 60); do [ -n "$(near $1)" ] && break; sleep 0.2; done; [ -n "$(near $1)" ] || { echo "FAILED: $1 not listed"; exit 1; }; cmd a "to $(near $1)"; }
job() { raw "$1"; wait_for a phase choosing; pick ${TO:-Cuarto}; } # listed, then chosen
game() { raw 'game 0100abcd00010000\nname Un juego\npage 3\n'"$2"; wait_for a phase parts; cmd a "parts $1"; wait_for a phase choosing; pick Cuarto; } # what of it goes, then where
wait_for a state ready; wait_for b state ready
R=sdmc:/config/OmniLaunch
mkdir -p "$W/a/sdmc:/roms/gb"
rom() { head -c 200000 /dev/urandom > "$W/a/sdmc:/roms/gb/$1.gb"; job "files\nname $1\nfile roms/gb/$1.gb\n"; }
same() { cmp "$W/a/sdmc:/roms/gb/$2.gb" "$W/$1/sdmc:/roms/gb/$2.gb"; }
echo "-- without pairing"
TO= ; head -c 9 /dev/zero > "$W/a/sdmc:/roms/gb/nadie.gb"; raw "files\nname nadie\nfile roms/gb/nadie.gb\n"; wait_for a phase choosing; sleep 2; ! grep -q ^near= "$W/a/$D/status.txt"; cmd a cancel; wait_for a error cancel; echo "nobody receives: nobody listed"
touch "$W/b/$R/receiving.txt"; sleep 2
s=$(val a serial); rom uno; wait_for b phase asking; [ "$(val b known)" = 0 ]; [ "$(val b with)" = Sala ]; wait_for a with Cuarto
[ ! -e "$W/a/$D/pair.bin" ]; [ ! -e "$W/b/$D/pair.bin" ]
cmd b reject; wait_for a error rejected; [ ! -e "$W/a/$D/pair.bin" ]; [ ! -e "$W/b/$D/pair.bin" ]; echo "a no leaves nothing behind"
rom dos; wait_for b phase asking; [ "$(val b known)" = 0 ]; cmd b "accept 0"; wait_for a serial $((s+2)); [ -z "$(val a error)" ]; same b dos
[ "$(val a peer)" = Cuarto ]; wait_for b peer Sala; echo "sent, and known from now on"
rom tres; wait_for b phase asking; [ "$(val b known)" = 1 ]; cmd b "accept 0"; wait_for a serial $((s+3)); [ -z "$(val a error)" ]; same b tres; echo "known the second time"
rm "$W/b/$D/pair.bin"; cmd b forget; wait_for b peer ''
rom cuatro; wait_for b phase asking; [ "$(val b known)" = 0 ]; cmd b "accept 0"; wait_for a serial $((s+4)); [ -z "$(val a error)" ]; same b cuatro; echo "the other one forgot: asked again"
run c $NC Estudio 10.9.0.3; wait_for c state ready; touch "$W/c/$R/receiving.txt"; sleep 3
TO=Estudio; rom cinco; TO=
wait_for c phase asking; [ "$(val b job)" = "" ]; cmd c "accept 0"; wait_for a serial $((s+5)); [ -z "$(val a error)" ]; same c cinco; echo "two receive: the chosen one"
raw "files\nname seis\nfile roms/gb/cinco.gb\n"; wait_for a phase choosing; sleep 2; [ "$(grep -c '^near=' "$W/a/$D/status.txt")" = 2 ]; cmd a cancel; wait_for a error cancel; echo "none chosen"
rm "$W/b/$R/receiving.txt" "$W/c/$R/receiving.txt"; cmd c quit; for x in a b; do cmd $x forget; wait_for $x peer ''; done; sleep 6
echo "-- paired with a code"
cmd a show; wait_for a code '??????'; cmd b "join $(val a code)"; wait_for b peer Sala; wait_for a peer Cuarto; echo "paired"
head -c 400000000 /dev/urandom > "$W/a/game0"; head -c 5000000 /dev/urandom > "$W/a/game1"
mkdir -p "$W/a/sdmc:/config/OmniLaunch/control_cache"; { printf "\xff\xd8"; head -c 60000 /dev/urandom; } > "$W/a/sdmc:/config/OmniLaunch/control_cache/0100ABCD00010000.jpg"
s=$(val a serial)
game 3
wait_for b phase asking; [ "$(val b name)" = "Un juego" ]; cmp "$W/a/$R/control_cache/0100ABCD00010000.jpg" "$W/b/$D/icon.jpg"; echo "its picture is there while it asks"; wait_for a phase waiting
cmd b "accept 5"; wait_for b phase copying
sleep 0.4; ip -n $NA link set va down; echo "cut"; wait_for b phase lost 250; ip -n $NA link set va up; ip -n $NA route add default dev va 2>/dev/null || true
wait_for b phase copying; echo "back"
echo "1 0100000000000001" > "$W/b/$D/game.txt"; wait_for a phase paused; echo "waits for the game"; sleep 3
echo "0 0" > "$W/b/$D/game.txt"
wait_for a serial $((s+1)) 400; wait_for b job ''; [ -z "$(val a error)" ]; cmp "$W/a/game0" "$W/b/game0"; cmp "$W/a/game1" "$W/b/game1"; cmp "$W/a/sdmc:/config/OmniLaunch/control_cache/0100ABCD00010000.jpg" "$W/b/$D/icon.jpg"; [ "$(val b page)" = 3 ]; echo "game sent, with its picture"
mkdir -p "$W/a/sdmc:/roms/snes"; head -c 3000000 /dev/urandom > "$W/a/sdmc:/roms/snes/Uno.sfc"
job 'files\ntitle 00000000000000aa\nname Uno\nfile roms/snes/Uno.sfc\n'; wait_for b phase asking; cmd b "accept 0"; wait_for a serial $((s+2)); cmp "$W"/{a,b}/sdmc:/roms/snes/Uno.sfc; [ -z "$(val a error)" ]; [ "$(val b path)" = roms/snes/Uno.sfc ]; echo "rom sent"
G=sdmc:/config/OmniLaunch/covers; mkdir -p "$W/a/$G"; { printf "\xff\xd8"; head -c 70000 /dev/urandom; } > "$W/a/$G/00000000000000AA.jpg"; mkdir -p "$W/a/sdmc:/slaunch"; cp "$W/a/$G/00000000000000AA.jpg" "$W/a/sdmc:/slaunch/x.jpg"
job 'files\ntitle 00000000000000aa\nname Uno\nfile roms/snes/Uno.sfc\nart config/OmniLaunch/covers/00000000000000AA.jpg|slaunch/x.jpg\nart config/OmniLaunch/config.json|slaunch/x.jpg\n'; wait_for b phase asking; cmp "$W/a/sdmc:/slaunch/x.jpg" "$W/b/$D/icon.jpg"; [ "$(val b replaces)" = 0 ]; cmd b "accept 0"; wait_for a serial $((s+3)); [ -z "$(val a error)" ]; cmp "$W"/{a,b}/$G/00000000000000AA.jpg; [ ! -e "$W/b/sdmc:/config/OmniLaunch/config.json" ]; echo "only its picture was missing"
job 'files\ntitle 00000000000000aa\nname Uno\nfile roms/snes/Uno.sfc\n'; wait_for a error have; echo "already there"
echo otro > "$W/a/sdmc:/roms/snes/Uno.sfc"
job 'files\ntitle 00000000000000aa\nname Uno\nfile roms/snes/Uno.sfc\n'; wait_for b phase asking; [ "$(val b replaces)" = 1 ]; cmd b reject; wait_for a error rejected; echo "refused"
game 3; wait_for b phase asking; cmd b "accept 5"; wait_for b phase copying; cmd a cancel; wait_for a error cancel; wait_for b error stopped; echo "cancelled"
game 2; wait_for b phase asking; cmd b reject; wait_for a error rejected; raw 'game 0100abcd00010000\nname Un juego\n'; wait_for a phase parts; cmd a cancel; wait_for a error cancel; touch "$W/a/solo"; job 'game 0100abcd00010000\nname Un juego\n'; wait_for b phase asking; [ "$(val b parts | cut -d' ' -f5)" = 1 ]; cmd b reject; wait_for a error rejected; rm "$W/a/solo"; echo "parts: some, none, and a game alone is not asked about"
raw 'files\nname Malo\nfile atmosphere/package3\n'; wait_for a error path; echo "not that folder"
raw 'files\nname Falta\nfile roms/snes/no está.sfc\n'; wait_for a error read; [[ "$(val a fault)" == size*"no está.sfc" ]]; echo "a file that is not there: which one"
echo "-- several at once"
P="$W/a/sdmc:/roms/gba"; mkdir -p "$P"; for i in 1 2 3 4 5; do head -c $((i * 700000)) /dev/urandom > "$P/Juego é $i.gba"; done
item() { printf 'item\nfiles\ntitle %016x\nname Juego %s\nfile roms/gba/Juego é %s.gba\n' "$1" "$1" "$1"; }
list() { { for i in "$@"; do item $i; done; } > "$W/a/$D/job.txt"; cmd a send; wait_for a phase choosing; pick Cuarto; }
bsame() { for i in "$@"; do cmp "$W"/{a,b}"/sdmc:/roms/gba/Juego é $i.gba"; done; }
idle() { wait_for a job ''; wait_for b job ''; }
idle; s=$(val a serial); list 1 2 3; wait_for b phase asking; [ "$(val b batch)" = "1 3 2 0 0 0" ]; [ "$(val b total)" = 4200000 ]; [ "$(val b need | cut -d' ' -f1)" = 4200000 ]; cmd b "accept 0"
wait_for a serial $((s+1)); idle; [ -z "$(val a error)" ]; [ -z "$(val b error)" ]; bsame 1 2 3; [ "$(wc -l < "$W/b/$D/arrived.txt")" = 3 ]; [ "$(val a batch)" = "3 3 2 3 0 0" ]; echo "three, one yes"
list 1 2 9 4 9; wait_for b phase asking; [ "$(val b name)" = "Juego 4" ]; cmd b "accept 0"; wait_for a serial $((s+2)); idle; [ -z "$(val a error)" ]; bsame 4; [ "$(val a batch)" = "5 5 2 1 2 2" ]; [ "$(val a miss)" = "read Juego 9" ]; echo "two were there, two do not exist: the other one goes"
list 1 2; wait_for a serial $((s+3)); [ "$(val a error)" = have ]; idle; echo "all were there"
rm "$W"/b/sdmc:/roms/gba/*; list 1 2; wait_for b phase asking; cmd b reject; wait_for a serial $((s+4)); [ "$(val a error)" = rejected ]; idle; sleep 1; [ -z "$(ls "$W/b/sdmc:/roms/gba")" ]; echo "one no for all"
head -c 500000000 /dev/urandom > "$P/Juego é 7.gba"; list 1 7 2; wait_for b phase asking; cmd b "accept 0"; wait_for b name "Juego 7"; ip -n $NA link set va down; wait_for b phase lost 250; ip -n $NA link set va up; ip -n $NA route add default dev va 2>/dev/null || true
wait_for a serial $((s+5)) 400; idle; [ -z "$(val a error)" ]; bsame 1 7 2; echo "cut in the middle"
rm "$W"/b/sdmc:/roms/gba/*; list 1 7 2; wait_for b phase asking; cmd b "accept 0"; wait_for b name "Juego 7"; cmd b cancel; wait_for a serial $((s+6)); idle; [ "$(val a error)" = stopped ]; [ "$(val b error)" = cancel ]; bsame 1; [ "$(ls "$W/b/sdmc:/roms/gba" | wc -l)" = 1 ]; [ "$(wc -l < "$W/b/$D/arrived.txt")" = 1 ]; echo "stopped there: what was whole stays"
{ printf 'item\ngame 0100abcd00010000\nname Un juego\n'; item 2; } > "$W/a/$D/job.txt"; rm -f "$W/b/game0" "$W/b/game1"; cmd a send; wait_for a phase choosing; pick Cuarto; wait_for b phase asking; [ "$(val b batch | cut -d' ' -f3)" = 0 ]; cmd b "accept 5"; wait_for a serial $((s+7)) 400; idle; [ -z "$(val a error)" ]; cmp "$W/a/game0" "$W/b/game0"; bsame 2; echo "a game and a rom"
# One of the two is gone, or gives up, between one and the next: the other one does not wait for it.
for i in $(seq 11 20); do head -c $((i * 90000)) /dev/urandom > "$P/Juego é $i.gba"; done
rm "$W"/b/sdmc:/roms/gba/*; s=$(val a serial); list $(seq 11 20); wait_for b phase asking; cmd b "accept 0"; wait_for a serial $((s+1)) 100; idle; [ -z "$(val a error)$(val b error)" ]; [ "$(val a batch)" = "10 10 2 10 0 0" ]; bsame $(seq 11 20); echo "ten, one after the other"
rm "$W"/b/sdmc:/roms/gba/*; list 1 7 2 3; wait_for b phase asking; cmd b "accept 0"; wait_for b name "Juego 7"; ip -n $NB link set vb down; wait_for b phase lost 250; cmd a cancel; wait_for a job ''; [ "$(val a error)" = cancel ]; ip -n $NB link set vb up; ip -n $NB route add default dev vb 2>/dev/null || true
wait_for b job '' 100; [ "$(val b error)" = stopped ]; [ "$(val b batch | cut -d' ' -f4)" = 1 ]; bsame 1; echo "it gave up while out of reach: the other one ends too"
sleep 2; rm "$W"/b/sdmc:/roms/gba/*; list 1 7 2 3; wait_for b phase asking; cmd b "accept 0"; wait_for b name "Juego 7"; PB=$(ip netns pids $NB | head -1); [ -z "$PB" ] || kill -KILL $PB
sleep 1; for x in a b; do rm -f "$W/$x/$D/status.txt"; done; PA=$(ip netns pids $NA | head -1); [ -n "$PA" ] || run a $NA Sala 10.9.0.1; run b $NB Cuarto 10.9.0.2; wait_for b state ready
if [ -n "$PA" ]; then wait_for b phase asking 150; cmd b "accept 0"; idle; [ -z "$(val a error)" ]; bsame 1 7 2 3; echo "the one that receives started again: asked again, and all came"; else echo "both started again"; fi
[ ! -e "$W/b/$D/busy" ]; [ ! -e "$W/a/$D/busy" ]; [ ! -e "$W/b/$D/parts.txt" ]
cmd a speed; wait_for a last speed; [ -z "$(val a error)" ]; echo "speed"
# A transfer longer than the idle time: the module is still there to say how it went.
g++ -std=gnu++20 -O1 -w -DSHARE_IDLE_MS=4000 -I"$SRC" "$SRC"/*.cpp $WRAP -lcrypto -o "$W/quick"
for x in a b; do cmd $x quit; done; sleep 2; rm -f "$W/b/game0" "$W/b/game1"; touch "$W/b/$R/receiving.txt"
for x in "a $NA Sala 10.9.0.1" "b $NB Cuarto 10.9.0.2"; do set -- $x; (cd "$W/$1"; exec ip netns exec $2 env NICK=$3 IP=$4 "$W/quick") & done
(for i in $(seq 1 60); do touch "$W/b/$D/start"; sleep 1; done) &
wait_for a state ready; wait_for b state ready; s=$(val a serial); began=$(date +%s)
game 3; wait_for b phase asking; cmd b "accept 5"; wait_for a serial $((s+1)) 400
[ $(($(date +%s) - began)) -ge 5 ]; sleep 1.5; [ "$(val a serial)" = $((s+1)) ]; [ -z "$(val a error)" ]; cmp "$W/a/game0" "$W/b/game0"; echo "a long one: its end is still told"
rm "$W/b/$R/receiving.txt"
# The files of one console copied to another: it is another one.
mkdir -p "$W/d/$D"; cp "$W/a/$D/id2.bin" "$W/a/$D/pair.bin" "$W/d/$D/"; (cd "$W/d"; timeout 3 env NICK=Copia IP=127.0.0.1 "$W/share" || true); ! cmp -s "$W/a/$D/id2.bin" "$W/d/$D/id2.bin"; [ ! -e "$W/d/$D/pair.bin" ]
cp "$W/d/$D/id2.bin" "$W/d/same"; (cd "$W/d"; timeout 3 env NICK=Copia IP=127.0.0.1 "$W/share" || true); cmp "$W/d/same" "$W/d/$D/id2.bin"; echo "copied files: an identity of its own"
cat "$W/a/$D/log.txt" | tail -12; echo "E2E OK"
