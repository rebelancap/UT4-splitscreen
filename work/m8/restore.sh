#!/bin/sh
# Restore Austin's Saved\UTSplit + user_profile_2.local + Config from austin-saved-backup/ and verify the hashes.
set -e
S="$USERPROFILE/Documents/UnrealTournament/Saved"; B="$(dirname "$0")/austin-saved-backup"
if tasklist | grep -qi "UE4-Win64-Shipping"; then echo "UT is running: not restoring"; exit 1; fi
rm -rf "$S/UTSplit" "$S/Config"
cp -a "$B/UTSplit" "$B/Config" "$B/user_profile_2.local" "$S/"
cd "$S" && sha256sum -c --quiet "$OLDPWD/austin-saved-backup.sha256" && echo "restored, all hashes match"
cd "$S" && find UTSplit Config user_profile_2.local -type f | wc -l
