# Receitas de adaptação

[← Voltar à prática](README.md)

A prova pede para "adaptar e integrar funcionalidades trabalhadas em aula". Cada receita abaixo parte de um exemplo do repositório e diz **o que trocar**. Primeiro teste a ideia com `gst-launch-1.0`. Quando ela funcionar, passe para C (a sintaxe é a mesma do `gst_parse_launch`, exemplo 01).

Os pipelines `gst-launch` marcados com ✔ foram executados em 2026-12-02 (GStreamer 1.28.9), com recepção conferida pelo tamanho da saída decodificada. Os trechos em C foram compilados num arquivo de teste.

## Sumário

1. [Trocar a fonte](#1-trocar-a-fonte)
2. [Trocar resolução, taxa de quadros ou formato](#2-trocar-resolução-taxa-de-quadros-ou-formato)
3. [Trocar o codec (tabela de pares)](#3-trocar-o-codec)
4. [Efeitos de áudio e vídeo](#4-efeitos-de-áudio-e-vídeo)
5. [Mudar propriedades em tempo de execução (teclado, timer)](#5-mudar-propriedades-em-tempo-de-execução)
6. [Áudio + vídeo juntos](#6-áudio--vídeo-juntos)
7. [Multicast](#7-multicast)
8. [Gravar em arquivo (e por que o EOS importa)](#8-gravar-em-arquivo)
9. [RTCP com rtpbin](#9-rtcp-com-rtpbin)
10. [Simular perda e medir](#10-simular-perda-e-medir)
11. [Probes: contar, medir, descartar](#11-probes)
12. [Imagem sobre imagem (compositor)](#12-imagem-sobre-imagem)
13. [Depuração rápida](#13-depuração-rápida)
14. [Armadilhas que travam a prova](#14-armadilhas)

---

## 1. Trocar a fonte

| Quero | Elemento | Observação |
|---|---|---|
| Vídeo de teste | `videotestsrc pattern=ball is-live=true` | `pattern`: `smpte`, `snow`, `ball`, `circular`, `checkers-8`... `is-live=true` simula câmera |
| Webcam | `autovideosrc` ou `v4l2src device=/dev/video0` | `v4l2-ctl --list-devices` lista as câmeras |
| Arquivo (qualquer) | `uridecodebin uri=file:///caminho` | pads dinâmicos → `pad-added` (exemplo 03) |
| Arquivo (caminho) | `filesrc location=x.mp4 ! decodebin` | também tem `pad-added` |
| Tom de teste | `audiotestsrc wave=sine freq=440 is-live=true` | `wave`: `sine`, `square`, `saw`, `white-noise`, `ticks`... |
| Microfone | `autoaudiosrc` ou `pulsesrc` | |
| Tela (Linux/X11) | `ximagesrc use-damage=false` | |

Em C, uma propriedade enum é definida pelo nome com `gst_util_set_object_arg(G_OBJECT(src), "pattern", "ball")`. O exemplo 04 já aceita `test`, `mic` ou um arquivo como 3º argumento.

## 2. Trocar resolução, taxa de quadros ou formato

Use um `capsfilter` e **coloque antes dele** os conversores que permitem mudar cada coisa:

```
fonte ! videoconvert ! videoscale ! videorate ! video/x-raw,format=I420,width=1280,height=720,framerate=30/1 ! ...
```

- `videoscale` muda a resolução, `videorate` muda o FPS e `videoconvert` muda o formato de pixel. Sem eles, se a fonte não oferecer exatamente essas caps, aparece **`not-negotiated`**.
- No áudio, o equivalente é `audioconvert ! audioresample ! audio/x-raw,rate=48000,channels=1`.

```c
GstCaps *caps = gst_caps_from_string("video/x-raw,format=I420,width=1280,height=720,framerate=30/1");
g_object_set(capsfilter, "caps", caps, NULL);
gst_caps_unref(caps);
```

## 3. Trocar o codec

A regra: **o encoder e o payloader ficam no transmissor; o depayloader e o decoder, no receptor. As caps do `udpsrc` precisam bater com o payloader.**

### Áudio

| Codec | Transmissor (depois de `audioconvert ! audioresample`) | Caps do `udpsrc` no receptor | Receptor |
|---|---|---|---|
| L16 (aula) | `audio/x-raw,format=S16BE,layout=interleaved,rate=44100,channels=2 ! rtpL16pay pt=96` | `application/x-rtp,media=audio,clock-rate=44100,encoding-name=L16,encoding-params=(string)2,channels=2,payload=96` | `rtpL16depay` |
| PCMU (G.711 μ) | `audio/x-raw,rate=8000,channels=1 ! mulawenc ! rtppcmupay` | `...,clock-rate=8000,encoding-name=PCMU,payload=0` | `rtppcmudepay ! mulawdec` |
| PCMA (G.711 A) ✔ | `audio/x-raw,rate=8000,channels=1 ! alawenc ! rtppcmapay` | `...,clock-rate=8000,encoding-name=PCMA,payload=8` | `rtppcmadepay ! alawdec` |
| Opus ✔ | `opusenc bitrate=64000 ! rtpopuspay pt=96` | `...,clock-rate=48000,encoding-name=OPUS,payload=96` | `rtpopusdepay ! opusdec` |

Os três primeiros mais o Opus estão prontos em `04_audio_rtp_tx` e `05_audio_rtp_rx` (argumento `codec`).

### Vídeo

| Codec | Transmissor (depois do capsfilter) | Caps do `udpsrc` (`media=video,clock-rate=90000` em todos) | Receptor |
|---|---|---|---|
| H.264 (aula) | `x264enc tune=zerolatency speed-preset=ultrafast ! rtph264pay pt=96 config-interval=-1` | `encoding-name=H264,payload=96` | `rtph264depay ! h264parse ! avdec_h264` |
| VP8 ✔ | `vp8enc deadline=1 target-bitrate=500000 ! rtpvp8pay pt=96` | `encoding-name=VP8,payload=96` | `rtpvp8depay ! vp8dec` |
| MJPEG ✔ | `video/x-raw,format=I420 ! jpegenc quality=70 ! rtpjpegpay` | `encoding-name=JPEG,payload=26` | `rtpjpegdepay ! jpegdec` |
| MPEG-TS em RTP ✔ | `x264enc ... ! h264parse config-interval=-1 ! mpegtsmux alignment=7 ! rtpmp2tpay` | `encoding-name=MP2T,payload=33` | `rtpmp2tdepay ! tsdemux ! h264parse ! avdec_h264` |
| MPEG-TS puro (aula) | `... ! mpegtsmux alignment=7 ! udpsink` (sem RTP) | `video/mpegts,systemstream=true,packetsize=188` | `tsdemux ! h264parse ! avdec_h264` |

- `vp8enc deadline=1` é o modo tempo real. Sem ele o VP8 fica lento demais para ao vivo.
- O MJPEG **exige** `format=I420` antes do `jpegenc`. Sem isso o `videoconvert` escolhe Y444 e o `rtpjpegpay` reclama de *Invalid component* sem enviar nada (testado).
- Decoders H.264 alternativos: `avdec_h264` (libav) ou `openh264dec`. O exemplo 07 tenta os dois.

Exemplo VP8 ✔ (receptor primeiro):

```bash
gst-launch-1.0 udpsrc port=5004 caps="application/x-rtp,media=video,clock-rate=90000,encoding-name=VP8,payload=96" \
  ! rtpjitterbuffer latency=200 ! rtpvp8depay ! vp8dec ! videoconvert ! autovideosink
```

```bash
gst-launch-1.0 videotestsrc is-live=true ! video/x-raw,width=640,height=360,framerate=25/1 ! videoconvert \
  ! vp8enc deadline=1 target-bitrate=500000 ! rtpvp8pay pt=96 ! udpsink host=127.0.0.1 port=5004
```

## 4. Efeitos de áudio e vídeo

Insira o efeito **entre conversores** (`audioconvert ! EFEITO ! audioconvert` ou `videoconvert ! EFEITO ! videoconvert`) para evitar problemas de formato.

| Efeito | Elemento e propriedades |
|---|---|
| Volume / mudo | `volume volume=0.5 mute=false` (0 a 10) |
| Eco ✔ | `audioecho delay=250000000 intensity=0.5 feedback=0.3` (delay em ns) |
| Equalizador ✔ | `equalizer-3bands band0=6 band1=0 band2=-6` (dB; graves, médios, agudos) |
| Panorâmico | `audiopanorama panorama=-1.0` (−1 esquerda … 1 direita) |
| Tom / velocidade | `pitch pitch=1.5` / `scaletempo` |
| Brilho, contraste, saturação ✔ | `videobalance brightness=0.2 contrast=1.2 saturation=0` (saturação 0 = P&B) |
| Espelhar / girar ✔ | `videoflip video-direction=horiz` (`90r`, `180`, `vert`...) |
| Texto ✔ | `textoverlay text="CMP1103" valignment=top halignment=left font-desc="Sans 24"` |
| Relógio / tempo ✔ | `clockoverlay` (hora do sistema), `timeoverlay` (tempo do fluxo) |
| Recortar / bordas | `videocrop top=10 left=10`, `videobox` |
| Efeitos "TV" ✔ | `edgetv`, `agingtv`, `vertigotv` (plugin effectv) |

Os pipelines de efeitos de vídeo foram testados juntos:

```bash
gst-launch-1.0 videotestsrc ! video/x-raw,width=640,height=360 ! videoflip video-direction=horiz \
  ! videobalance saturation=0 ! textoverlay text="CMP1103" ! clockoverlay halignment=left ! videoconvert ! autovideosink
```

## 5. Mudar propriedades em tempo de execução

Muitas propriedades aceitam mudança em PLAYING. No `gst-inspect-1.0 x264enc`, a propriedade `bitrate` aparece como *changeable in ... PLAYING state*. Guarde o ponteiro do elemento, ou recupere-o com `gst_bin_get_by_name`, e chame `g_object_set` num callback do main loop.

**Controle pelo teclado** (stdin; Enter após cada tecla), compilado:

```c
#include <glib-unix.h>   /* já incluído nos exemplos */

static gboolean on_stdin(GIOChannel *ch, GIOCondition cond, gpointer data) {
  GstElement *vol = data;                       /* ex.: elemento "volume" */
  gchar *line = NULL;
  if (g_io_channel_read_line(ch, &line, NULL, NULL, NULL) != G_IO_STATUS_NORMAL) return G_SOURCE_CONTINUE;
  gdouble v; gboolean m;
  g_object_get(vol, "volume", &v, "mute", &m, NULL);
  switch (line[0]) {
    case '+': g_object_set(vol, "volume", MIN(v + 0.1, 10.0), NULL); break;
    case '-': g_object_set(vol, "volume", MAX(v - 0.1, 0.0), NULL);  break;
    case 'm': g_object_set(vol, "mute", !m, NULL);                   break;
  }
  g_object_get(vol, "volume", &v, "mute", &m, NULL);
  g_print("volume=%.1f mute=%d\n", v, m);
  g_free(line);
  return G_SOURCE_CONTINUE;
}

/* no main, antes de g_main_loop_run: */
GIOChannel *in = g_io_channel_unix_new(STDIN_FILENO);
g_io_add_watch(in, G_IO_IN, on_stdin, vol);
```

`STDIN_FILENO` vem de `<unistd.h>`. Para trocar o padrão do `videotestsrc` ou a saturação, use a mesma ideia com `gst_util_set_object_arg` e `g_object_set(balance, "saturation", ...)`.

**Mudança periódica com timer** (por exemplo, subir o bitrate a cada 5 s):

```c
static gboolean sobe_bitrate(gpointer data) {
  guint br; g_object_get(data, "bitrate", &br, NULL);
  g_object_set(data, "bitrate", br + 200, NULL);   /* x264enc: kbit/s */
  g_print("bitrate=%u kbit/s\n", br + 200);
  return G_SOURCE_CONTINUE;                      /* G_SOURCE_REMOVE para rodar uma vez */
}
g_timeout_add_seconds(5, sobe_bitrate, encoder);
```

## 6. Áudio + vídeo juntos

**Opção A: duas sessões RTP, uma porta para cada mídia.** É o padrão do RTP (RFC 3550: uma mídia por sessão). Rode o `04` na porta 5000 e o `06` na 5004 ao mesmo tempo, com os receptores `05` e `07`. Num único programa, coloque os dois ramos no mesmo `GstPipeline`. Eles compartilham o relógio, o que ajuda a sincronia (*lip sync*). A sincronia precisa entre sessões usa o RTCP (seção 9).

**Opção B: um MPEG-TS com as duas trilhas** ✔ (o contêiner multiplexa):

```bash
# receptor: tsdemux com nome; cada "d." pega um pad (vídeo, depois áudio)
gst-launch-1.0 udpsrc port=5000 caps="video/mpegts,systemstream=true" ! tsdemux name=d \
  d. ! queue ! h264parse ! avdec_h264 ! videoconvert ! autovideosink \
  d. ! queue ! aacparse ! avdec_aac ! audioconvert ! autoaudiosink
```

```bash
# transmissor: dois ramos entram no mesmo mpegtsmux (name=m)
gst-launch-1.0 mpegtsmux name=m alignment=7 ! udpsink host=127.0.0.1 port=5000 sync=false \
  videotestsrc is-live=true ! video/x-raw,width=640,height=360,framerate=25/1 ! videoconvert \
    ! x264enc tune=zerolatency speed-preset=ultrafast ! h264parse config-interval=-1 ! queue ! m. \
  audiotestsrc is-live=true ! audioconvert ! avenc_aac ! aacparse ! queue ! m.
```

Em C, os dois ramos ligam no mux com `gst_element_link(queue_video, mux)` e `gst_element_link(queue_audio, mux)`, que pedem os request pads. No receptor, o `pad-added` do `tsdemux` decide pelo prefixo das caps: `video/x-h264` vai para a fila de vídeo e `audio/mpeg` para a de áudio. É o mesmo padrão do exemplo 03.

## 7. Multicast

✔ Um transmissor e vários receptores na mesma rede local. Use um endereço da faixa 239.0.0.0/8 (escopo local):

```c
/* transmissor */
g_object_set(udpsink, "host", "239.1.1.1", "port", 5004, "auto-multicast", TRUE, "ttl-mc", 1, NULL);
/* receptor (cada um) */
g_object_set(udpsrc, "address", "239.1.1.1", "port", 5004, "auto-multicast", TRUE, NULL);
```

O UDP permite multicast; o TCP não (é ponto a ponto). Esse é um argumento a favor do UDP em streaming ao vivo.

## 8. Gravar em arquivo

| Formato | Cadeia final |
|---|---|
| MP4 | `h264parse ! mp4mux ! filesink location=x.mp4` |
| MKV | `h264parse ! matroskamux ! filesink location=x.mkv` |
| MPEG-TS | `h264parse ! mpegtsmux ! filesink location=x.ts` |
| WAV (áudio PCM) ✔ | `audioconvert ! wavenc ! filesink location=x.wav` |
| Opus/OGG | `opusenc ! oggmux ! filesink location=x.ogg` |

- **MP4 e WAV só ficam válidos com EOS.** O mux escreve o índice (MP4) ou o tamanho no cabeçalho (WAV) ao receber o EOS. Ao parar, envie `gst_element_send_event(pipeline, gst_event_new_eos())`, espere `GST_MESSAGE_EOS` no bus e só então mude para `GST_STATE_NULL`. Com `gst-launch-1.0`, use a opção **`-e`**. O exemplo 10 faz isso.
- MKV e TS toleram corte abrupto, por isso são mais seguros se o programa puder ser morto.
- **Gravar o que foi recebido:** `tee` logo após o `udpsrc` (exemplo 09 com 2º argumento) ou após o depayloader/`h264parse`, sem decodificar de novo.

## 9. RTCP com rtpbin

✔ O `rtpbin` junta jitter buffer, sessão RTP e RTCP (relatórios SR/RR, sincronia entre mídias). Use uma porta par para o RTP e a ímpar seguinte para o RTCP:

```bash
# receptor: RTP 5000, RTCP recebido em 5001, RTCP enviado (RR) para 5005 do transmissor
gst-launch-1.0 rtpbin name=rb latency=200 \
  udpsrc port=5000 caps="application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96" ! rb.recv_rtp_sink_0 \
  rb. ! rtph264depay ! h264parse ! avdec_h264 ! videoconvert ! autovideosink \
  udpsrc port=5001 ! rb.recv_rtcp_sink_0 \
  rb.send_rtcp_src_0 ! udpsink host=127.0.0.1 port=5005 sync=false async=false
```

```bash
# transmissor
gst-launch-1.0 rtpbin name=rb \
  videotestsrc is-live=true ! video/x-raw,width=640,height=360,framerate=25/1 ! videoconvert \
    ! x264enc tune=zerolatency speed-preset=ultrafast ! rtph264pay pt=96 config-interval=-1 ! rb.send_rtp_sink_0 \
  rb.send_rtp_src_0 ! udpsink host=127.0.0.1 port=5000 \
  rb.send_rtcp_src_0 ! udpsink host=127.0.0.1 port=5001 sync=false async=false \
  udpsrc port=5005 ! rb.recv_rtcp_sink_0
```

No receptor, `rb.` sem nome de pad liga o pad *sometimes* `recv_rtp_src_0_<ssrc>_<pt>`, que aparece quando chega o primeiro pacote. Em C, isso exige `pad-added` no `rtpbin`.

## 10. Simular perda e medir

- **Sem root** ✔: `identity drop-probability=0.1` entre o payloader e o `udpsink` do transmissor. Em C: `g_object_set(identity, "drop-probability", 0.1f, NULL)`, que é um `gfloat`.
- **Com root**: `scripts/netem.sh perda 10`, `scripts/netem.sh atraso 50 40` ou `scripts/netem.sh tudo 30 50 40`. **Remova depois** com `scripts/netem.sh limpar`.
- **Medir**: o `05` e o `07` mostram `[STATS]` (pushed, lost, late) e `[LOSS]` por pacote. Experimente várias latências do jitter buffer (0, 50, 200, 1000 ms), como no relatório da aula. Com latência pequena aparecem `late`/`[DROP]`; com latência grande aparece só a perda real, mas o atraso cresce.

## 11. Probes

Um *pad probe* executa código para cada buffer ou evento que passa num pad. Ele roda na **thread de streaming**: nada de GTK nem operações demoradas ali.

```c
static GstPadProbeReturn conta(GstPad *pad, GstPadProbeInfo *info, gpointer data) {
  GstBuffer *buf = GST_PAD_PROBE_INFO_BUFFER(info);
  guint64 *bytes = data;
  *bytes += gst_buffer_get_size(buf);
  /* GST_BUFFER_PTS(buf) = timestamp de apresentação */
  return GST_PAD_PROBE_OK;      /* GST_PAD_PROBE_DROP descarta o buffer; GST_PAD_PROBE_REMOVE remove o probe */
}

GstPad *pad = gst_element_get_static_pad(encoder, "src");
gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, conta, &total_bytes, NULL);
gst_object_unref(pad);
```

Usos: taxa de bits (exemplo 06), FPS (exemplo 07), perdas pelo evento `GstRTPPacketLost` com `GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM` (exemplo 05) e descarte proposital de buffers.

## 12. Imagem sobre imagem

✔ O `compositor` mistura várias entradas de vídeo. As propriedades de cada entrada ficam nos pads (`sink_N::xpos`...):

```bash
gst-launch-1.0 compositor name=c sink_1::xpos=440 sink_1::ypos=250 sink_1::width=192 sink_1::height=108 \
  ! videoconvert ! autovideosink \
  videotestsrc ! video/x-raw,width=640,height=360 ! c. \
  videotestsrc pattern=ball ! video/x-raw,width=640,height=360 ! c.
```

O equivalente para áudio é `audiomixer`. Em C: `GstPad *p = gst_element_request_pad_simple(comp, "sink_%u"); g_object_set(p, "xpos", 440, NULL);`.

## 13. Depuração rápida

```bash
GST_DEBUG=3 ./build/07_video_rtp_rx                   # avisos e erros de todos os elementos
GST_DEBUG=rtpjitterbuffer:5 ./build/05_audio_rtp_rx   # detalhes de um elemento só
gst-launch-1.0 -v ...                                  # mostra as caps negociadas em cada pad
GST_DEBUG_DUMP_DOT_DIR=/tmp ./build/10_tee_gravacao    # grafo do pipeline (com a linha C abaixo)
```

```c
GST_DEBUG_BIN_TO_DOT_FILE(GST_BIN(pipeline), GST_DEBUG_GRAPH_SHOW_ALL, "pipeline");
/* dot -Tpng /tmp/pipeline.dot -o pipeline.png */
```

## 14. Armadilhas

| Sintoma | Causa provável | Correção |
|---|---|---|
| `not-negotiated` | Caps incompatíveis entre dois elementos | Ponha `videoconvert`/`audioconvert`/`videoscale`/`audioresample` antes do capsfilter. Use `gst-launch-1.0 -v` para ver as caps |
| Receptor parado, sem erro | `udpsrc` sem `caps`, ou caps diferentes das do payloader | Copie as caps da tabela da seção 3. Confira `payload` e `clock-rate` |
| Vídeo só aparece depois de vários segundos | Receptor entrou depois do keyframe e não tem SPS/PPS | `config-interval=-1` no `rtph264pay`/`h264parse` e `key-int-max` pequeno no `x264enc` |
| Atraso grande ou crescente no transmissor | `x264enc` sem `tune=zerolatency`; `udpsink` com `sync=true` | `tune=zerolatency speed-preset=ultrafast`; `sync=false async=false` no `udpsink` |
| Um ramo do `tee` trava os outros | Falta `queue` depois do `tee` | Uma `queue` no início de cada ramo |
| `tee → queue → mp4mux` falha com *no common format* | O `queue → mux` foi ligado antes do `tee → queue` e pegou um pad de **áudio** do mux | Ligue de montante para jusante ou use `gst_element_link_pads(q, "src", mux, "video_%u")` (exemplo 10) |
| MP4 gravado não abre | Pipeline parado sem EOS | Envie EOS e espere a mensagem (seção 8) |
| MJPEG não sai do transmissor (*Invalid component*) | Formato 4:4:4 | `video/x-raw,format=I420` antes do `jpegenc` |
| Pads de `decodebin`/`tsdemux`/`rtpbin` não ligam | São pads *sometimes* | Ligue no callback `pad-added` (exemplos 03 e 09) |
| `address already in use` | Outro receptor na mesma porta | Feche o outro ou troque a porta |
| Áudio picotando com latência 0 | Jitter buffer sem folga | `latency=200` (resultado do relatório da aula) |
| Elemento `NULL` no `gst_element_factory_make` | Plugin não instalado | `gst-inspect-1.0 nome`. Instale o pacote ou use alternativa (`openh264enc`, `openh264dec`) |
