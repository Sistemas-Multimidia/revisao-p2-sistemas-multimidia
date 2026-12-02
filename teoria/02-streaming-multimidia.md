# 2. Streaming multimídia: codificação, transmissão e recepção

[← Voltar ao índice](../README.md)

## 2.1 O que é streaming

**Streaming** é a entrega contínua de mídia pela rede, em que o receptor **começa a reproduzir antes de receber tudo**. O oposto é o *download* completo (baixa o arquivo inteiro e depois toca).

| Tipo | Exemplo | Requisito principal | Transporte típico |
|---|---|---|---|
| **Sob demanda** (VoD, mídia armazenada) | YouTube, Netflix | Qualidade, tolera alguns segundos de buffer | HTTP/TCP (HLS, DASH) |
| **Ao vivo** (*live*) | Transmissão de aula, jogo ao vivo | Atraso baixo a moderado | SRT, RTMP, HLS de baixa latência |
| **Interativo / conversacional** | Chamada de voz/vídeo, VoIP | **Latência muito baixa** (< ~150 ms numa direção) | RTP/UDP, WebRTC |

> Mídia **contínua** (áudio, vídeo) tem restrição temporal: cada amostra/quadro tem um instante certo para ser apresentado. Mídia **discreta** (texto, imagem) não.

## 2.2 Visão de ponta a ponta

```
TRANSMISSOR (servidor)
  Captura ──► Conversão ──► Codificação ──► Empacotamento ──► envio
  mic/cam/     formato,       Opus, H.264     RTP / MPEG-TS     udpsink
  arquivo      taxa, resol.   (ou PCM cru)
                                                                  │
                                                         rede IP (UDP): atraso, jitter, perda
                                                                  ▼
RECEPTOR (cliente)
  Recepção ──► Jitter buffer ──► Desempacotamento ──► Decodificação ──► Apresentação
  udpsrc        reordena e        depay / demux        decoder           sink + sincronização
  (+ caps)      absorve jitter
```

No GStreamer, cada caixa é um ou mais **elementos** (ver [`05-pipelines-gstreamer.md`](05-pipelines-gstreamer.md)):

| Etapa | Áudio | Vídeo |
|---|---|---|
| Captura / fonte | `audiotestsrc`, `autoaudiosrc`, `pulsesrc`, `filesrc`/`uridecodebin` | `videotestsrc`, `autovideosrc`, `v4l2src`, `uridecodebin` |
| Conversão | `audioconvert`, `audioresample`, `capsfilter` | `videoconvert`, `videoscale`, `videorate`, `capsfilter` |
| Codificação | `opusenc`, `mulawenc`, `avenc_aac`, (L16 = sem codec) | `x264enc`, `openh264enc`, `vp8enc` |
| Empacotamento | `rtpL16pay`, `rtpopuspay`, `rtppcmupay` | `rtph264pay`, `h264parse ! mpegtsmux`, `rtpmp2tpay` |
| Transmissão | `udpsink`, `srtsink`, `rtspclientsink` | idem |
| Recepção | `udpsrc` (+ **caps**), `rtspsrc`, `srtsrc` | idem |
| Jitter buffer | `rtpjitterbuffer` | `rtpjitterbuffer` |
| Desempacotamento | `rtpL16depay`, `rtpopusdepay` | `rtph264depay`, `tsdemux` |
| Decodificação | `opusdec`, `mulawdec` | `avdec_h264`, `openh264dec`, `decodebin` |
| Apresentação | `autoaudiosink` | `autovideosink`, `gtk4paintablesink` |

## 2.3 Codificação

### Por que codificar (comprimir)?

- Vídeo cru 640×360, 25 fps, I420 (12 bits/pixel): `640 × 360 × 1,5 B × 25 ≈ 8,6 MB/s ≈ 69 Mbps`. Com H.264 a 500 kbps → ~140:1.
- Áudio cru de CD: 1411 kbps; Opus 64 kbps → ~22:1.

### Codificação de vídeo (resumo do que foi visto na P1 e usado na P2)

- **Redundância espacial** (dentro do quadro): blocos parecidos, transformada (DCT) + quantização, como no JPEG.
- **Redundância temporal** (entre quadros): quadros vizinhos são muito parecidos → codifica-se a **diferença** em relação a um quadro de referência usando **estimação/compensação de movimento** (vetores de movimento + resíduo).
- **Tipos de quadro:**
  - **I** (intra): independente, maior; ponto de entrada para decodificar (quadro-chave; em H.264, **IDR**).
  - **P** (preditivo): depende de quadros anteriores.
  - **B** (bipreditivo): depende de anteriores e posteriores → **aumenta a latência** (o codificador precisa esperar quadros futuros) e muda a ordem de transmissão.
- **GOP** (Group of Pictures): sequência entre dois quadros I. GOP longo → mais compressão, porém recuperação de erro e entrada no fluxo mais lentas.
- **Para streaming ao vivo de baixa latência** (como no trabalho da disciplina):
  - `x264enc tune=zerolatency` → sem quadros B e sem *lookahead*.
  - `speed-preset=ultrafast` → menos CPU, menos atraso de codificação.
  - `key-int-max=<fps>` → um quadro-chave por segundo (cliente que entra no meio começa a ver rápido; erro se propaga por no máximo ~1 s).
  - `bitrate=500` (kbit/s) → controla a banda.
  - `h264parse config-interval=-1` (ou `rtph264pay config-interval=-1`) → reenvia **SPS/PPS** (parâmetros do decodificador) junto de todo quadro-chave. Sem isso, um cliente que conecta depois do início **não consegue decodificar** (causa clássica de "pacotes chegando, mas sem vídeo").

### Codificação de áudio

Ver [`01-som-e-audio-digital.md`](01-som-e-audio-digital.md). No trabalho da disciplina usamos **L16 (PCM sem compressão)**: simples e sem latência de codec, mas consome ~1,4 Mbps. Uma adaptação natural é trocar para **Opus** (`opusenc ! rtpopuspay`).

## 2.4 Transmissão

### Contêiner (*container*) × codec × protocolo

Três coisas diferentes, que costumam ser confundidas:

| Conceito | Função | Exemplos |
|---|---|---|
| **Codec** | Comprime/descomprime a mídia | H.264, H.265, VP8, Opus, AAC, MP3 |
| **Contêiner / multiplexador** | Junta fluxos (áudio + vídeo + legendas), com tempos | MP4, MKV, WebM, **MPEG-TS** |
| **Protocolo de transporte/entrega** | Leva os dados pela rede | **UDP**, **RTP**, TCP, HTTP (HLS/DASH), SRT, RTSP (controle), WebRTC |

### MPEG-TS (usado na Parte 2 do trabalho)

- *Transport Stream*: contêiner feito para **transmissão** (TV digital, IPTV), tolerante a perdas.
- Pacotes de **188 bytes** fixos, começando com o byte de sincronismo `0x47`; cada pacote tem um **PID** que diz a qual fluxo pertence.
- Tabelas **PAT/PMT** descrevem os programas e fluxos → o `tsdemux` só cria o pad de vídeo **depois de ler essas tabelas** (por isso o receptor usa o sinal `pad-added`).
- `mpegtsmux alignment=7` → `7 × 188 = 1316 bytes` por datagrama UDP, abaixo do limite de payload UDP num quadro Ethernet (MTU 1500 − 20 IP − 8 UDP = **1472 bytes**) → **sem fragmentação IP**.

### Protocolos de entrega mais comuns

| Protocolo | Transporte | Latência | Comentário |
|---|---|---|---|
| **RTP/UDP** | UDP | Muito baixa | Base de VoIP e WebRTC; usado no trabalho de áudio |
| MPEG-TS/UDP | UDP | Muito baixa | Usado no trabalho de vídeo; VLC abre `udp://@:5000` |
| **RTSP** | Controle (TCP) + mídia RTP | Baixa | "Controle remoto" (PLAY/PAUSE/TEARDOWN); câmeras IP |
| **SRT** | UDP com retransmissão (ARQ) | Baixa/configurável | Contribuição ao vivo pela internet (EduStream) |
| RTMP | TCP | Média | Ingestão em plataformas de *live* |
| **HLS / DASH** | HTTP/TCP, segmentos | Alta (segundos) | Streaming adaptativo (troca de qualidade conforme a banda) |
| **WebRTC** | RTP/SRTP sobre UDP | Muito baixa | Navegadores, videochamada |

### Unicast × multicast × broadcast

- **Unicast:** um destinatário (`udpsink host=192.168.0.10`). Cada cliente custa uma cópia do fluxo.
- **Multicast:** um envio, vários receptores inscritos num grupo (`224.0.0.0`–`239.255.255.255`). Eficiente em LAN/IPTV.
- **Broadcast:** todos da sub-rede.

## 2.5 Recepção

Tarefas do receptor:

1. **Receber** os datagramas (`udpsrc port=5000`). Como **UDP não descreve o formato**, o receptor precisa ser informado dos **caps** (ex.: `application/x-rtp, media=audio, clock-rate=44100, encoding-name=L16, ...`). Se transmissor e receptor discordarem, não há áudio/vídeo.
2. **Absorver jitter e reordenar** (`rtpjitterbuffer latency=N`), usando número de sequência e timestamp RTP.
3. **Detectar e tratar perdas** (contar, sinalizar, ocultar).
4. **Desempacotar / demultiplexar** (`rtpL16depay`, `tsdemux`).
5. **Decodificar** (`opusdec`, `avdec_h264`).
6. **Sincronizar e apresentar** no instante certo (o *sink* usa o relógio do pipeline; com `sync=false` mostra assim que chega — menor atraso, mas sem ritmo garantido).

## 2.6 Qualidade de serviço (QoS) e QoE

- **QoS** (rede): banda, **latência**, **jitter**, **perda**. Ver [`04-latencia-jitter-buffering-perda.md`](04-latencia-jitter-buffering-perda.md).
- **QoE** (experiência): o que o usuário percebe — travamentos, cortes de áudio, atraso numa conversa, tempo para começar a tocar.
- Técnicas para adaptar a mídia à rede: ajustar **bitrate** do codificador, resolução e fps; **streaming adaptativo** (várias versões, o cliente escolhe); **FEC/retransmissão**.

## 2.7 Resumo

- Streaming = reproduzir enquanto recebe. Tempo real/interativo pede **UDP + RTP**; sob demanda usa **HTTP/TCP** com buffer grande.
- Cadeia: **captura → conversão → codificação → empacotamento → rede → recepção → jitter buffer → desempacotamento → decodificação → apresentação**.
- Codec ≠ contêiner ≠ protocolo.
- Baixa latência em vídeo: `tune=zerolatency`, sem quadros B, GOP curto, SPS/PPS repetidos.
