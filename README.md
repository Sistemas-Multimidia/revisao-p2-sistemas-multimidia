# Revisão P2 — CMP1103 Sistemas Multimídia (2026.2)

Material de estudo para a P2: resumos de teoria com questões resolvidas e exemplos práticos em **C + GStreamer** derivados do código desenvolvido em aula ([`streaming_with_gstreamer`](https://github.com/Sistemas-Multimidia/streaming_with_gstreamer)).

## O que cai na prova

**Teoria**

| Tópico | Resumo |
|---|---|
| Som e áudio digital: amostragem, PCM e compressão | [`teoria/01-som-e-audio-digital.md`](teoria/01-som-e-audio-digital.md) |
| Streaming multimídia: codificação, transmissão e recepção | [`teoria/02-streaming-multimidia.md`](teoria/02-streaming-multimidia.md) |
| Protocolos UDP e RTP | [`teoria/03-udp-e-rtp.md`](teoria/03-udp-e-rtp.md) |
| Latência, jitter, buffering e perda de pacotes | [`teoria/04-latencia-jitter-buffering-perda.md`](teoria/04-latencia-jitter-buffering-perda.md) |
| Estrutura e funcionamento de pipelines multimídia | [`teoria/05-pipelines-gstreamer.md`](teoria/05-pipelines-gstreamer.md) |
| **Questões de revisão com respostas** (cálculos, conceitos e pipelines com erro) | [`teoria/questoes-de-revisao.md`](teoria/questoes-de-revisao.md) |

**Prática:** aplicação multimídia individual em C/C++ com GStreamer, adaptando e integrando o que foi feito em aula.

| Material | Conteúdo |
|---|---|
| [`pratica/README.md`](pratica/README.md) | Como compilar e rodar; mapa dos 11 exemplos |
| [`pratica/src/`](pratica/src) | Os exemplos (`01` a `11`), um conceito por arquivo |
| [`pratica/receitas.md`](pratica/receitas.md) | Adaptações prontas: trocar fonte/codec, efeitos, teclado, áudio+vídeo, multicast, gravação, RTCP, perdas, armadilhas |
| [`pratica/referencia-api.md`](pratica/referencia-api.md) | Cola da API C do GStreamer |
| [`simulado/`](simulado/README.md) | **Simulado da prática**: 5 questões no formato da prova, com [soluções testadas e comentadas](simulado/solucoes/README.md) |

## Os exemplos e a relação com a aula

| Exemplo | Base na aula | Adaptação |
|---|---|---|
| `04_audio_rtp_tx` / `05_audio_rtp_rx` | `transmissor.c` / `receptor.c` (L16 RTP/UDP, `[LOSS]` `[DROP]` `[STATS]`) | Codec Opus e PCMU, fonte microfone/arquivo, volume, timeout |
| `08_video_mpegts_tx` / `09_video_mpegts_rx` | Parte 2 (H.264 → MPEG-TS → UDP, branch `feature/interface-grafica`, em C++) | Reescritos em C; gravação do TS recebido |
| `06_video_rtp_tx` / `07_video_rtp_rx` | Junta as duas partes: H.264 da Parte 2 com RTP + jitter buffer da Parte 1 | Taxa de bits e FPS medidos por probes |
| `10_tee_gravacao` | — | `tee`: pré-visualização + arquivo MP4 + RTP, EOS correto |
| `11_gtk4_receptor` | Interface GTK4 do branch `feature/interface-grafica` | Em C, vídeo dentro da janela e estatísticas ao vivo |
| `01`–`03` | Fundamentos (`videotestsrc`, `videoconvert`, `gst-inspect`) | `parse_launch`, pipeline manual, pads dinâmicos |

## Começo rápido

```bash
cd pratica && cmake -S . -B build && cmake --build build -j
```

Em dois terminais, áudio igual ao da aula:

```bash
./build/05_audio_rtp_rx 5000 200 l16
```

```bash
./build/04_audio_rtp_tx 127.0.0.1 5000 test l16
```

Dependências e demais pares estão em [`pratica/README.md`](pratica/README.md). Os testes automáticos ficam em [`scripts/testar-exemplos.sh`](scripts/testar-exemplos.sh). A emulação de rede com `tc netem` está em [`scripts/netem.sh`](scripts/netem.sh).

## Estado da verificação

Em 2026-12-02, num container Fedora 44 com GStreamer 1.28.9 e GTK 4.22.5:

- os 11 exemplos compilam sem avisos (`-Wall -Wextra`);
- os 11 testes do `scripts/testar-exemplos.sh` passam: pares de áudio L16, Opus e PCMU; vídeo RTP e MPEG-TS; `tee` gerando um MP4 válido; perda simulada detectada; GUI GTK4 recebendo vídeo (Xvfb);
- os pipelines marcados com ✔ em [`receitas.md`](pratica/receitas.md) foram executados;
- as 6 soluções do simulado compilam sem avisos e os 8 testes do `simulado/testar-simulado.sh` passam.

Áudio e vídeo foram conferidos por contadores e logs, não ouvidos nem vistos. Não houve teste entre duas máquinas reais nem com webcam.

## Checklist para o dia da prova

- [ ] Clonar este repositório e o da aula, e compilar **antes** de começar (`cmake --build`).
- [ ] Conferir os plugins: `gst-inspect-1.0 x264enc avdec_h264 rtpjitterbuffer`.
- [ ] Testar a ideia com `gst-launch-1.0` e só depois passar para C.
- [ ] Partir do exemplo mais próximo e mudar **uma coisa por vez**, compilando a cada passo.
- [ ] Receptor sem dados? Confira as **caps do `udpsrc`** e a porta.
- [ ] `not-negotiated`? Ponha conversores (`videoconvert`, `audioconvert`, `videoscale`, `audioresample`) antes de capsfilters e encoders.
- [ ] Depois de `tee`, sempre `queue`. Gravando MP4, sempre **EOS** antes de parar.
- [ ] `GST_DEBUG=3` e `gst-launch-1.0 -v` para diagnosticar.

## Referências

- Repositório da aula: <https://github.com/Sistemas-Multimidia/streaming_with_gstreamer> (branches `main` e `feature/interface-grafica`)
- Tutoriais básicos do GStreamer: <https://gstreamer.freedesktop.org/documentation/tutorials/basic/index.html>
- RFC 3550 (RTP/RTCP), RFC 3551 (perfil A/V, *payload types*), RFC 6184 (H.264 sobre RTP), RFC 7587 (Opus sobre RTP)
- ITU-T G.711 (PCM μ-law/A-law) e G.114 (tempo de transmissão de ida)
