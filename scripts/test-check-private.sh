#!/usr/bin/env bash
# Proves that check-private.sh blocks bad content and accepts good content.
set -eu
script="$(cd "$(dirname "$0")" && pwd)/check-private.sh"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"
git init -q .
fails=0
try() { # expected-exit, file name, content
  git rm -rqf --cached . 2>/dev/null || true
  rm -f -- "$2"
  printf '%s\n' "$3" > "$2"
  git add -f -- "$2"
  got=0; bash "$script" --staged >/dev/null 2>&1 || got=$?
  if [ "$got" != "$1" ]; then echo "FAILED: $2 expected $1 got $got"; fails=1; fi
}
s="/"
try 0 good.txt "see https://example.com and version 9.0.7"
try 0 .env.example "MOODFIELD_AI_API_KEY""="
try 1 .env "A=1"
try 1 a.txt "MOODFIELD_AI_API_KEY""=abc"
try 1 b.txt "s""k-abcdefghijklmnopqrstuvwxyz"
try 1 c.txt "host 192.""168.1.20"
try 1 d.txt "host 100.""101.5.6"
try 1 e.txt "D"":\\Projects\\thing"
try 1 f.txt "path ${s}home${s}someone/x"
try 1 g.wav "x"
mkdir userdata; echo SecretHost > userdata/private-words.txt
try 1 h.txt "the name is secrethost"
try 0 i.txt "nothing here"
[ "$fails" = 0 ] && echo "Privacy check tests passed"
exit "$fails"
