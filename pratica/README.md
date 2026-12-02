# Prática: exemplos em C com GStreamer

[← Voltar ao índice](../README.md)

Onze programas pequenos, um conceito por arquivo, todos em C (C11) com a API do GStreamer 1.x. Os de rede formam pares transmissor/receptor. Os exemplos 04, 05, 08 e 09 reproduzem em C as cadeias do repositório da aula, [`streaming_with_gstreamer`](https://github.com/Sistemas-Multimidia/streaming_with_gstreamer). Os demais cobrem as adaptações mais prováveis na prova.

## Mapa dos exemplos

| # | Arquivo | O que mostra | Par |
|---|---|---|---|
| 01 | [`01_parse_launch.c`](src/01_parse_launch.c) | `gst_parse_launch` (sintaxe do `gst-launch`), `gst_bin_get_by_name`, bus bloqueante | — |
| 02 | [`02_pipeline_manual.c`](src/02_pipeline_manual.c) | elementos um a um, `capsfilter`, enum por nome, `GMainLoop`, bus watch, query de posição | — |
| 03 | [`03_pads_dinamicos.c`](src/03_pads_dinamicos.c) | `uridecodebin` + sinal `pad-added`, ramos áudio/vídeo, `volume`, `videobalance`, duração, seek | — |
| 04 | [`04_audio_rtp_tx.c`](src/04_audio_rtp_tx.c) | **transmissor de áudio da aula** (L16) + Opus e PCMU, fonte teste/microfone/arquivo | → 05 |
| 05 | [`05_audio_rtp_rx.c`](src/05_audio_rtp_rx.c) | **receptor de áudio da aula**: `rtpjitterbuffer`, `[LOSS]`, `[DROP]`, `[STATS]`, timeout | ← 04 |
| 06 | [`06_video_rtp_tx.c`](src/06_video_rtp_tx.c) | vídeo H.264 em RTP (`x264enc zerolatency` → `rtph264pay`), probe de taxa | → 07, 11 |
| 07 | [`07_video_rtp_rx.c`](src/07_video_rtp_rx.c) | receptor RTP H.264 com jitter buffer, decoder com fallback, FPS medido | ← 06, 10 |
| 08 | [`08_video_mpegts_tx.c`](src/08_video_mpegts_tx.c) | **Parte 2 da aula**: H.264 em MPEG-TS sobre UDP (`mpegtsmux alignment=7`) | → 09 |
| 09 | [`09_video_mpegts_rx.c`](src/09_video_mpegts_rx.c) | **Parte 2 da aula**: `tsdemux` (pad-added) → decoder; gravação opcional com `tee` | ← 08 |
| 10 | [`10_tee_gravacao.c`](src/10_tee_gravacao.c) | `tee` com request pads: pré-visualização + arquivo MP4/MKV/TS + RTP; EOS no Ctrl+C | → 07 |
| 11 | [`11_gtk4_receptor.c`](src/11_gtk4_receptor.c) | interface **GTK4**: vídeo na janela (`gtk4paintablesink`), porta/latência, estatísticas | ← 06 |

## Dependências

Fedora:

```bash
sudo dnf install gcc cmake pkgconf-pkg-config gstreamer1-devel gstreamer1-plugins-base-devel \
  gstreamer1-plugins-good gstreamer1-plugins-bad-free gstreamer1-plugins-ugly gstreamer1-plugins-base-tools \
  gstreamer1-plugin-openh264 gstreamer1-plugin-libav gstreamer1-plugin-gtk4 gtk4-devel
```

Ubuntu/Debian:

```bash
sudo apt install build-essential cmake pkg-config libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-libav \
  gstreamer1.0-tools gstreamer1.0-gtk4 libgtk-4-dev
```

Se o pacote do `gtk4paintablesink` não existir na distribuição (Ubuntu 22.04), o exemplo 11 usa `autovideosink` e o vídeo abre em outra janela. Sem `gtk4-devel`/`libgtk-4-dev`, o CMake apenas pula o exemplo 11.

Para conferir se um elemento existe:

```bash
gst-inspect-1.0 x264enc
```

## Compilar

```bash
cd pratica
cmake -S . -B build
cmake --build build -j
```

Sem CMake, um exemplo isolado também compila direto:

```bash
gcc src/05_audio_rtp_rx.c -o rx $(pkg-config --cflags --libs gstreamer-1.0)
```

```bash
gcc src/11_gtk4_receptor.c -o gui $(pkg-config --cflags --libs gstreamer-1.0 gtk4)
```

## Rodar os pares (dois terminais)

Áudio, igual à aula (L16, porta 5000, jitter buffer de 200 ms):

```bash
./build/05_audio_rtp_rx 5000 200 l16
```

```bash
./build/04_audio_rtp_tx 127.0.0.1 5000 test l16
```

Troque `l16` por `opus` ou `pcmu` **nos dois lados**. No transmissor, `test` pode virar `mic` ou o caminho de um arquivo de áudio/vídeo.

Vídeo H.264 em RTP:

```bash
./build/07_video_rtp_rx 5004 200
```

```bash
./build/06_video_rtp_tx 127.0.0.1 5004 test 800
```

Vídeo em MPEG-TS (Parte 2 da aula):

```bash
./build/09_video_mpegts_rx 5000
```

```bash
./build/08_video_mpegts_tx 127.0.0.1 5000 test
```

Gravação + rede + pré-visualização (grava 10 s e para sozinho; o 07 recebe ao mesmo tempo):

```bash
./build/10_tee_gravacao saida.mp4 10 127.0.0.1 5004
```

```bash
./build/03_pads_dinamicos saida.mp4
```

Interface GTK4 (o `auto` já começa a receber):

```bash
./build/11_gtk4_receptor 5004 auto
```

Entre duas máquinas, troque `127.0.0.1` pelo IP do receptor e libere a porta UDP no firewall dele.

## Testes automáticos

O script [`../scripts/testar-exemplos.sh`](../scripts/testar-exemplos.sh) roda cada par por alguns segundos e confere os logs. Os critérios são: `[STATS]` com pacotes recebidos, FPS próximo de 25, pad H.264 criado pelo `tsdemux`, MP4 válido segundo o `gst-discoverer-1.0`, perda detectada com `identity drop-probability` e a GUI recebendo pacotes. Sem tela, ele sobe um `Xvfb`. Sem placa de som, o `autoaudiosink` cai em `fakesink`.

```bash
scripts/testar-exemplos.sh pratica/build
```

Em 2026-12-02, os 11 testes passaram num container Fedora 44 com GStreamer 1.28.9 e GTK 4.22.5. Áudio e vídeo foram verificados por logs e contadores, não ouvidos nem vistos.

## Ver também

- [`receitas.md`](receitas.md): trechos prontos para adaptar (trocar fonte, codec, efeitos, multicast, gravar, áudio + vídeo juntos...).
- [`referencia-api.md`](referencia-api.md): cola da API em C.
- [`../teoria/05-pipelines-gstreamer.md`](../teoria/05-pipelines-gstreamer.md): conceitos (estados, pads, caps, bus).
