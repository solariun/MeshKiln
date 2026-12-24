#!/bin/sh
# Announces NAME.local for this machine on the local network (mDNS, through avahi), and again
# whenever an address changes. Usage: name.sh NAME     Run by meshkiln-name.service.
# Both kinds of address are announced: without an IPv6 one, a Mac waits 5 seconds for it each time.
# MeshKiln itself answers on IPv4, which browsers then use at once.
# SPDX-License-Identifier: MIT
name=$1.local; pids=""; old=""
stop() { for p in $pids; do kill "$p" 2>/dev/null; wait "$p" 2>/dev/null; done; pids=""; }
trap 'stop; exit 0' TERM INT
addresses() {   # the IPv4 one used to leave this network, else the first; and that card's own IPv6 one
  r=$(ip -4 route get 1.1.1.1 2>/dev/null | head -n 1)
  a=$(echo "$r" | sed -n 's/.* src \([0-9.]*\).*/\1/p'); d=$(echo "$r" | sed -n 's/.* dev \([^ ]*\).*/\1/p')
  [ -n "$a" ] || a=$(hostname -I 2>/dev/null | awk '{ print $1 }')
  [ -z "$d" ] || a="$a $(ip -6 -o addr show dev "$d" scope link 2>/dev/null | sed -n 's/.*inet6 \([0-9a-f:]*\).*/\1/p' | head -n 1)"
  echo $a
}
alive() { [ -n "$pids" ] || return 1; for p in $pids; do kill -0 "$p" 2>/dev/null || return 1; done; }
while :; do
  new=$(addresses)
  if [ "$new" != "$old" ] || ! alive; then
    stop
    [ -z "$new" ] || echo "$name is $new"
    for a in $new; do avahi-publish -a -R "$name" "$a" & pids="$pids $!"; done
    old=$new
  fi
  sleep 15 & wait $!
done
