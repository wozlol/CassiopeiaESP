#!/bin/zsh
cd "$(dirname "$0")/.." || exit 1
python3 tools/vault_import.py
echo
read -r '?Press Enter to close.'
