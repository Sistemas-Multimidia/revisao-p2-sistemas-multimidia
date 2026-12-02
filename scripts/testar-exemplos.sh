#!/usr/bin/env bash
# Roda cada par transmissor/receptor por alguns segundos e confere os logs.
# Pensado para rodar sem tela (Xvfb) e sem placa de som (autoaudiosink cai em fakesink),
# por exemplo dentro de um container. Uso: scripts/testar-exemplos.sh [pasta_build=pratica/build]
set -u
B="${1:-pratica/build}"
LOG="$(mktemp -d)"
T=6                      # segundos por teste
falhas=0

if [ -z "${DISPLAY:-}" ] && command -v Xvfb >/dev/null; then
  Xvfb :99 -screen 0 1280x720x24 >/dev/null 2>&1 &
  XVFB=$!; export DISPLAY=:99; sleep 1
fi

par() {  # nome  "tx args"  "rx args"  padrão_esperado_no_rx
  local nome="$1" tx="$2" rx="$3" esperado="$4"
  timeout -s INT "$T" $rx >"$LOG/$nome.rx" 2>&1 &
  local rxpid=$!; sleep 0.5
  timeout -s INT "$((T-1))" $tx >"$LOG/$nome.tx" 2>&1
  wait "$rxpid"
  if grep -Eq "$esperado" "$LOG/$nome.rx"; then echo "OK    $nome"
  else echo "FALHA $nome (veja $LOG/$nome.rx e .tx)"; falhas=$((falhas+1)); fi
}

sozinho() {  # nome  "cmd"  padrão_esperado
  local nome="$1" cmd="$2" esperado="$3"
  timeout -s INT "$T" $cmd >"$LOG/$nome.log" 2>&1
  if grep -Eq "$esperado" "$LOG/$nome.log"; then echo "OK    $nome"
  else echo "FALHA $nome (veja $LOG/$nome.log)"; falhas=$((falhas+1)); fi
}

sozinho 01_parse_launch   "$B/01_parse_launch"                    "Pipeline:"
sozinho 02_pipeline_manual "$B/02_pipeline_manual ball 320 240 30 0" "posição: 0:00:0[2-9]"

par audio_l16  "$B/04_audio_rtp_tx 127.0.0.1 5000 test l16"  "$B/05_audio_rtp_rx 5000 200 l16"  "\[STATS\].*pushed=[1-9]"
par audio_opus "$B/04_audio_rtp_tx 127.0.0.1 5002 test opus" "$B/05_audio_rtp_rx 5002 200 opus" "\[STATS\].*pushed=[1-9]"
par audio_pcmu "$B/04_audio_rtp_tx 127.0.0.1 5006 test pcmu" "$B/05_audio_rtp_rx 5006 200 pcmu" "\[STATS\].*pushed=[1-9]"
par video_rtp  "$B/06_video_rtp_tx 127.0.0.1 5004 test"      "$B/07_video_rtp_rx 5004 200"      "\[STATS\] fps~(1[0-9]|2[0-9])"
par video_ts   "$B/08_video_mpegts_tx 127.0.0.1 5010 test"   "$B/09_video_mpegts_rx 5010 $LOG/rx.ts" "criou o pad .*video/x-h264"

# 10: grava 4 s em MP4 e transmite; o 07 recebe ao mesmo tempo
timeout -s INT 8 "$B/07_video_rtp_rx" 5020 200 >"$LOG/tee.rx" 2>&1 &
rxpid=$!; sleep 0.5
( cd "$LOG" && timeout 10 "$OLDPWD/$B/10_tee_gravacao" rec.mp4 4 127.0.0.1 5020 >"$LOG/tee.tx" 2>&1 )
wait "$rxpid"
if grep -q "arquivo finalizado" "$LOG/tee.tx" && command -v gst-discoverer-1.0 >/dev/null \
   && gst-discoverer-1.0 "$LOG/rec.mp4" 2>&1 | grep -q "Duration: 0:00:0[3-5]" \
   && grep -Eq "\[STATS\].*pushed=[1-9]" "$LOG/tee.rx"; then echo "OK    10_tee_gravacao (mp4 válido + RTP recebido)"
else echo "FALHA 10_tee_gravacao (veja $LOG/tee.*)"; falhas=$((falhas+1)); fi
sozinho 03_pads_dinamicos "$B/03_pads_dinamicos $LOG/rec.mp4" "Trilha ligada: video/x-raw"

# Perda simulada sem root: identity drop-probability descarta 10% dos pacotes RTP antes do udpsink
par perda_10pct "gst-launch-1.0 -q audiotestsrc is-live=true ! audioconvert ! audioresample ! audio/x-raw,format=S16BE,layout=interleaved,rate=44100,channels=2 ! rtpL16pay pt=96 ! identity drop-probability=0.1 ! udpsink host=127.0.0.1 port=5040" \
    "$B/05_audio_rtp_rx 5040 200 l16" "\[STATS\].*lost=[1-9]"

# 11: GUI GTK4 em modo "auto" recebendo o vídeo do 06 (o vídeo é desenhado no gtk4paintablesink)
if [ -x "$B/11_gtk4_receptor" ]; then
  par gtk4_receptor "$B/06_video_rtp_tx 127.0.0.1 5030 test" "$B/11_gtk4_receptor 5030 auto" "\[GUI\] Recebendo .*pacotes=[1-9]"
fi

echo "Logs em $LOG — falhas: $falhas"
[ -n "${XVFB:-}" ] && kill "$XVFB"
exit "$falhas"
