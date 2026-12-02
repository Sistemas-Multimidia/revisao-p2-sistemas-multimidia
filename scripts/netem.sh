#!/usr/bin/env bash
# Emula condições de rede na interface loopback (lo) com tc/netem. Precisa de sudo.
#
#   scripts/netem.sh atraso  [ms=50] [variacao_ms=40]   # latência + jitter
#   scripts/netem.sh perda   [pct=10]                   # perda aleatória
#   scripts/netem.sh rajada  [pct=10] [correlacao=25]   # perda em rajadas
#   scripts/netem.sh tudo    [pct=30] [ms=50] [var=40]  # perda + atraso + jitter (experimento da aula)
#   scripts/netem.sh banda   [taxa=1mbit]               # limita a banda
#   scripts/netem.sh ver                                # mostra a regra atual
#   scripts/netem.sh limpar                             # REMOVE a regra (sempre faça ao terminar!)
#
# Afeta TODO o tráfego local (inclusive outros programas). Interface: IFACE=eth0 scripts/netem.sh ...
set -euo pipefail
IF="${IFACE:-lo}"

aplicar() {  # usa "replace": cria ou substitui a regra, sem erro "File exists"
  echo "+ tc qdisc replace dev $IF root netem $*"
  sudo tc qdisc replace dev "$IF" root netem "$@"
}

case "${1:-ver}" in
  atraso) aplicar delay "${2:-50}ms" "${3:-40}ms" distribution normal ;;
  perda)  aplicar loss "${2:-10}%" ;;
  rajada) aplicar loss "${2:-10}%" "${3:-25}%" ;;
  tudo)   aplicar loss "${2:-30}%" delay "${3:-50}ms" "${4:-40}ms" ;;
  banda)  aplicar rate "${2:-1mbit}" ;;
  ver)    tc qdisc show dev "$IF" ;;
  limpar) sudo tc qdisc del dev "$IF" root 2>/dev/null || true; tc qdisc show dev "$IF" ;;
  *) sed -n '2,12p' "$0"; exit 1 ;;
esac
