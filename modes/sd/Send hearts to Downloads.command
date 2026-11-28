#!/bin/bash
# Double click this on a Mac. It copies the hearted pictures of the folder it is in into the Downloads folder.
cd "$(dirname "$0")" || exit 1
if [ ! -f hearts.txt ]; then
  echo "No hearted pictures in this folder."
  read -n 1 -s -r -p "Press any key"
  exit 0
fi
n=0
while IFS= read -r name; do
  name="${name%$'\r'}"
  if [ -n "$name" ] && [ -f "$name" ]; then
    cp -p "$name" "$HOME/Downloads/" && n=$((n+1))
  fi
done < hearts.txt
echo "Copied $n pictures to your Downloads folder."
open "$HOME/Downloads"
read -n 1 -s -r -p "Press any key to close"
