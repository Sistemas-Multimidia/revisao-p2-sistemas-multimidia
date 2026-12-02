#!/usr/bin/env bash
# Testa as soluções do simulado contra os transmissores/receptores da pasta pratica.
# Sem tela usa Xvfb; sem placa de som o autoaudiosink cai em fakesink.
# Uso: simulado/testar-simulado.sh [build_simulado=simulado/build] [build_pratica=pratica/build]
set -u
S="${1:-simulado/build}"
P="${2:-pratica/build}"
LOG="$(mktemp -d)"
falhas=0

if [ -z "${DISPLAY:-}" ] && command -v Xvfb >/dev/null; then
  Xvfb :98 -screen 0 1280x720x24 >/dev/null 2>&1 &
  XVFB=$!; export DISPLAY=:98; sleep 1
fi

confere() {  # nome arquivo padrão...  (todos os padrões precisam aparecer)
  local nome="$1" arq="$2"; shift 2
  for p in "$@"; do
    if ! grep -Eq "$p" "$arq"; then
      echo "FALHA $nome: faltou /$p/ (veja $arq)"; falhas=$((falhas+1)); return
    fi
  done
  echo "OK    $nome"
}

# Q1: teclado no receptor (comandos chegam pelo stdin), áudio L16 do transmissor da aula
( sleep 2; echo "++"; echo m; echo m; echo -; sleep 1; echo s; sleep 1; echo q ) \
  | timeout -s INT 10 "$S/q1_rx_audio_teclado" 5100 200 >"$LOG/q1.rx" 2>&1 &
rx=$!; sleep 0.5
timeout -s INT 6 "$P/04_audio_rtp_tx" 127.0.0.1 5100 test l16 >"$LOG/q1.tx" 2>&1
wait $rx
confere q1_teclado "$LOG/q1.rx" "\[VOL\] 1\.20 \(mudo: não\)" "mudo: sim" "\[VOL\] 1\.10" \
  "\[STATS\] pushed=[1-9]" "Saindo"

# Q2: áudio + vídeo
timeout -s INT 7 "$S/q2_av_rx" 5110 200 >"$LOG/q2.rx" 2>&1 &
rx=$!; sleep 0.5
timeout -s INT 6 "$S/q2_av_tx" 127.0.0.1 5110 >"$LOG/q2.tx" 2>&1
wait $rx
confere q2_audio_video "$LOG/q2.rx" "audio pushed=[1-9][0-9]+ .* \| video pushed=[1-9][0-9]+"

# Q3: OSD sem perda e com 5% de perda simulada
timeout -s INT 7 "$S/q3_rx_video_osd" 5120 200 >"$LOG/q3.rx" 2>&1 &
rx=$!; sleep 0.5
timeout -s INT 6 "$P/06_video_rtp_tx" 127.0.0.1 5120 test >"$LOG/q3.tx" 2>&1
wait $rx
confere q3_osd "$LOG/q3.rx" "\[OSD\] RTP: [1-9][0-9]* pkt/s .* fps: (1[5-9]|2[0-9])"

timeout -s INT 8 "$S/q3_rx_video_osd" 5122 200 >"$LOG/q3p.rx" 2>&1 &
rx=$!; sleep 0.5
timeout -s INT 7 gst-launch-1.0 -q videotestsrc is-live=true pattern=ball ! video/x-raw,width=640,height=360,framerate=25/1 \
  ! x264enc tune=zerolatency speed-preset=ultrafast bitrate=800 key-int-max=25 ! rtph264pay pt=96 config-interval=-1 \
  ! identity drop-probability=0.05 ! udpsink host=127.0.0.1 port=5122 >"$LOG/q3p.tx" 2>&1
wait $rx
confere q3_osd_perda "$LOG/q3p.rx" "perdidos: [1-9][0-9]* \([0-9.]+%\)"

# Q4: teclado no transmissor; o 07 recebe
timeout -s INT 12 "$P/07_video_rtp_rx" 5130 200 >"$LOG/q4.rx" 2>&1 &
rx=$!; sleep 0.5
( sleep 2; echo p; echo "++"; sleep 3; echo c; echo "-"; sleep 3; echo q ) \
  | timeout -s INT 11 "$S/q4_tx_video_teclado" 127.0.0.1 5130 800 >"$LOG/q4.tx" 2>&1
wait $rx
confere q4_teclado "$LOG/q4.tx" "padrão=smpte" "bitrate=1200" "preto e branco" "bitrate=1000" \
  "taxa medida=[1-9][0-9]* kbit/s \(configurada=1200\)" "Saindo"
confere q4_recepcao "$LOG/q4.rx" "\[STATS\] fps~(1[5-9]|2[0-9])"

# Q5: toca e grava 4 s; arquivo precisa ser Opus válido
timeout -s INT 10 "$S/q5_rx_audio_grava" 5140 "$LOG/q5.ogg" 4 >"$LOG/q5.rx" 2>&1 &
rx=$!; sleep 0.5
timeout -s INT 6 "$P/04_audio_rtp_tx" 127.0.0.1 5140 test opus >"$LOG/q5.tx" 2>&1
wait $rx
gst-discoverer-1.0 "$LOG/q5.ogg" >"$LOG/q5.disc" 2>&1
confere q5_grava "$LOG/q5.rx" "arquivo finalizado"
confere q5_arquivo "$LOG/q5.disc" "Duration: 0:00:0[3-5]" "Opus"

echo "Logs em $LOG — falhas: $falhas"
[ -n "${XVFB:-}" ] && kill "$XVFB"
exit "$falhas"
