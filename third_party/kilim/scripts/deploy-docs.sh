#!/usr/bin/env bash
# Builds the documentation on the docs host and publishes it to kilim.tuntii.com,
# without screenshots (CI's docs job makes those and publishes on every push to master).
# The host (ssh alias, default hostlab) needs iyi 0.22.0, python3-markdown and
# python3-pygments; nginx serves /var/www/kilim (kilim.tuntii.com.conf there).
#   bash scripts/deploy-docs.sh [ssh-host]
set -euo pipefail
host="${1:-hostlab}"
cd "$(dirname "$0")/.."
ssh "$host" 'rm -rf /root/kilim-docs && mkdir -p /root/kilim-docs'
git ls-files -z | tar --null -T - -cf - | ssh "$host" 'cd /root/kilim-docs && tar -xf -'
ssh "$host" 'set -e
  export PATH="$HOME/.local/bin:$PATH"
  cd /root/kilim-docs
  python3 scripts/build-docs.py --out /root/kilim-docs/_site
  rsync -a --delete /root/kilim-docs/_site/ /var/www/kilim/'
echo "published https://kilim.tuntii.com"
