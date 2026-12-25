#!/usr/bin/env bash
# The smallest program, a window with a line of text, against the last release: red when it
# got more than LIMIT per mille bigger. Growth that is meant raises LIMIT in its pull request,
# where it is seen. Run in CI on each system.
set -e
LIMIT=20
last=$(git ls-remote --tags --refs --sort=-v:refname origin 'v*' | head -1 | sed 's,.*/,,')
git fetch -q --depth=1 origin tag "$last"
git worktree add -q --force ../last_release "$last"
for d in ../last_release .; do
  cat > $d/examples/one_window.iyi <<'P'
module examples/one_window

import kilim

Kilim.window("One window", 240, 120, Kilim.label("Hello")).run
P
  (cd $d && iyi build --release examples/one_window.iyi -o one_window)
done
size() { wc -c < "$1/$(cd "$1" && ls one_window one_window.exe 2>/dev/null | head -1)" | tr -d ' '; }
was=$(size ../last_release); now=$(size .)
echo "The smallest program: $was bytes in $last, $now bytes here ($(((now - was) * 1000 / was)) per mille)" | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
[ $(((now - was) * 1000)) -le $((was * LIMIT)) ] || { echo "More than $LIMIT per mille bigger."; exit 1; }
