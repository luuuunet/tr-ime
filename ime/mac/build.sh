#!/bin/sh
set -eu
cd "$(dirname "$0")"
rm -rf TR智输入.app
mkdir -p "TR智输入.app/Contents/MacOS"
cp Info.plist "TR智输入.app/Contents/Info.plist"
swiftc -O -framework Cocoa -framework InputMethodKit -framework Foundation \
  main.swift TRInputController.swift -o "TR智输入.app/Contents/MacOS/TRIME"
echo "built TR智输入.app"
echo "copy it to ~/Library/Input Methods/ and log out once, then enable TR智输入"
