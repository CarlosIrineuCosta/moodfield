#!/usr/bin/env bash
# Rejects secrets, private addresses, absolute paths and private file types.
# Usage: check-private.sh --staged | --all
set -u
cd "$(git rev-parse --show-toplevel)" || exit 2

case "${1:---staged}" in
  --staged) list() { git diff --cached --name-only --diff-filter=ACMR -z; } ;;
  --all)    list() { git ls-files -z; } ;;
  *) echo "Use --staged or --all" >&2; exit 2 ;;
esac

patterns=(
  'sk-[A-Za-z0-9_-]{20,}'
  'gh[pousr]_[A-Za-z0-9]{20,}'
  'github_pat_[A-Za-z0-9_]{20,}'
  'AKIA[0-9A-Z]{16}'
  'hf_[A-Za-z0-9]{20,}'
  'BEGIN [A-Z ]*PRIVATE KEY'
  '(API_KEY|TOKEN|SECRET|PASSWORD)=[^[:space:]]+'
  '(^|[^0-9.])10\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}([^0-9.]|$)'
  '(^|[^0-9.])192\.168\.[0-9]{1,3}\.[0-9]{1,3}'
  '(^|[^0-9.])172\.(1[6-9]|2[0-9]|3[01])\.[0-9]{1,3}\.[0-9]{1,3}'
  '(^|[^0-9.])100\.(6[4-9]|[7-9][0-9]|1[01][0-9]|12[0-7])\.[0-9]{1,3}\.[0-9]{1,3}'
  '(^|[^A-Za-z])[A-Za-z]:(\\\\?|/)[A-Za-z_]'
  '/(home|Users)/[A-Za-z0-9_]'
)
# Optional private words, one per line. Git ignores this file.
words="userdata/private-words.txt"

bad=0
report() { echo "BLOCKED $1: $2" >&2; bad=1; }

while IFS= read -r -d '' file; do
  case "$file" in
    .env.example|*/.env.example) ;;
    .env|.env.*|*/.env|*/.env.*|*.vst3|*.dll|*.exe|*.wav|*.rf64|*.flac|*.fxp|*.vstpreset|*.key|*.pem|*.log)
      report "$file" "private file type" ;;
  esac
done < <(list)

# Searches the staged content of all listed files in one call. It prints no matched text.
search() { # reason, git grep arguments
  local reason=$1 out code=0; shift
  out=$(list | GIT_LITERAL_PATHSPECS=1 xargs -0 -r git grep --cached -In --no-color "$@" -- 2>&1) || code=$?
  # xargs returns 123 when git grep finds nothing. An error also prints text.
  if [ -n "$out" ]; then
    while IFS= read -r line; do report "$(cut -d: -f1,2 <<<"$line")" "$reason"; done <<<"$out"
  elif [ "$code" -ne 0 ] && [ "$code" -ne 123 ]; then
    report "search" "failed with code $code"
  fi
}

args=()
for pattern in "${patterns[@]}"; do args+=(-e "$pattern"); done
search "matches a private pattern" -E "${args[@]}"
[ -s "$words" ] && search "contains a private word" -i -F -f "$words"

[ "$bad" -eq 0 ] && echo "Privacy check passed"
exit "$bad"
