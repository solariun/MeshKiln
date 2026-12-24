#!/bin/sh
# Announces NAME.local for this machine on the local network (mDNS, through avahi), and again
# whenever the address changes. Usage: name.sh NAME     Run by meshkiln-name.service.
# SPDX-License-Identifier: MIT
name=$1.local; pid=""; old=""
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null; exit 0' TERM INT
address() {   # the one used to leave this network, else the first
  a=$(ip -4 route get 1.1.1.1 2>/dev/null | sed -n 's/.* src \([0-9.]*\).*/\1/p' | head -n 1)
  [ -n "$a" ] || a=$(hostname -I 2>/dev/null | awk '{ print $1 }')
  echo "$a"
}
while :; do
  new=$(address)
  if [ "$new" != "$old" ] || [ -z "$pid" ] || ! kill -0 "$pid" 2>/dev/null; then
    [ -z "$pid" ] || { kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; pid=""; }
    if [ -n "$new" ]; then echo "$name is $new"; avahi-publish -a -R "$name" "$new" & pid=$!; fi
    old=$new
  fi
  sleep 15 & wait $!
done
