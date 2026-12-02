# 4. Latência, jitter, buffering e perda de pacotes

[← Voltar ao índice](../README.md)

## 4.1 Latência

**Latência (atraso fim a fim / "boca-a-ouvido" / "câmera-a-tela")**: tempo entre o evento ser capturado no transmissor e ser apresentado no receptor.

### Componentes

```
latência total = captura + processamento/conversão + CODIFICAÇÃO (quadro + lookahead)
               + empacotamento + filas de envio
               + PROPAGAÇÃO (distância) + transmissão (tamanho/banda) + filas nos roteadores
               + JITTER BUFFER + decodificação + buffer do dispositivo de saída (sink)
```

| Componente | Depende de | Como reduzir |
|---|---|---|
| Codificação | Tamanho do quadro do codec, quadros B, lookahead | `tune=zerolatency`, quadros de áudio curtos |
| Propagação | Distância física (~5 µs/km na fibra) | — (física) |
| Transmissão | Tamanho do pacote / banda do enlace | Mais banda, pacotes menores |
| Filas na rede | Congestionamento | Menor bitrate, QoS |
| **Jitter buffer** | Propriedade `latency` | **Dimensionar ao jitter real** |
| Sink / placa de som | Buffer do dispositivo | `sync=false`, buffers menores |

No trabalho da disciplina, com `latency=200 ms` o pipeline reportou **330 ms** de latência mínima (200 ms do jitter buffer + ~130 ms do sink de áudio); com 1000 ms → **1130 ms**.

### Limites aceitáveis (ITU-T G.114, conversação, uma direção)

| Atraso | Percepção |
|---|---|
| < 150 ms | Bom para conversa interativa |
| 150–400 ms | Aceitável, com algum desconforto |
| > 400 ms | Inaceitável para conversação |

Streaming **sob demanda** tolera vários segundos (buffer grande); **ao vivo** de baixa latência mira 1–5 s; **interativo** (VoIP, jogos, videochamada) < ~150–200 ms.

## 4.2 Jitter

**Jitter = variação do atraso** entre pacotes consecutivos. Mesmo que o atraso médio seja 50 ms, um pacote pode levar 10 ms e o seguinte 90 ms.

```
Transmissor envia a cada 20 ms:   |----|----|----|----|----|
                                  P1   P2   P3   P4   P5
Chegada sem jitter:                 |----|----|----|----|----|      (espaçamento constante)
Chegada com jitter:                 |-|------|--|-------|-|          (espaçamento irregular)
                                                         (P4 pode até chegar antes de P3 → reordenação)
```

- **Causas:** filas variáveis nos roteadores (congestionamento), rotas diferentes, Wi-Fi (retransmissões na camada de enlace), escalonamento do SO.
- **Efeito sem tratamento:** como áudio/vídeo precisam ser tocados em ritmo constante, um pacote que chega "tarde" causa **lacuna (corte/travamento)**; pacotes fora de ordem tocados na ordem de chegada causam distorção.
- **Medida:** fórmula do RTP (média móvel com ganho 1/16, ver [`03-udp-e-rtp.md`](03-udp-e-rtp.md#jitter-calculado-pelo-rtp-rfc-3550-641)); no GStreamer, `avg-jitter` em `stats` do `rtpjitterbuffer`.

## 4.3 Buffering e o jitter buffer

**Buffer de reprodução / jitter buffer:** o receptor **segura os pacotes por um tempo fixo** (a "latência" do buffer) antes de tocar. Assim:

1. Pacotes atrasados **até** esse limite ainda chegam a tempo.
2. Pacotes fora de ordem são **reordenados** pelo número de sequência.
3. A saída fica com **ritmo constante**, definido pelos timestamps RTP.
4. Duplicados são descartados.

```
chegada irregular ──► [ P1 P2 _ P4 P3 ... ]  (espera "latency" ms, ordena por seqnum) ──► saída regular
```

### O trade-off fundamental

| Buffer pequeno | Buffer grande |
|---|---|
| Menor latência | Maior latência |
| Mais pacotes chegam "tarde demais" → **descartados** (cortes) | Absorve mais jitter → reprodução estável |
| Bom para interatividade | Bom para estabilidade/streaming não interativo |

**Regra:** o buffer deve ser **ligeiramente maior que o jitter máximo esperado** (ou, em termos do atraso, `latency ≥ atraso_máximo − atraso_mínimo`). Maior que isso só adiciona atraso sem ganho.

> **Jitter buffer não recupera perda real.** Se o pacote nunca chega, nenhum tamanho de buffer resolve. Para isso existem retransmissão, FEC e PLC (seção 4.4).

**Buffer adaptativo:** ajusta o tamanho dinamicamente conforme o jitter medido (WebRTC faz isso). O `rtpjitterbuffer` do GStreamer tem latência fixa configurável.

### Resultados do trabalho da disciplina (netem `delay 50ms 40ms`, ou seja, atrasos ~10 a ~90 ms)

| `latency` do `rtpjitterbuffer` | Latência do pipeline | Perdas/descartes | Áudio |
|---|---|---|---|
| **0 ms** | — | Muitos `[LOSS]` e `[DROP] too-late` | Cortes frequentes |
| **200 ms** | 330 ms | `lost=0`, `late=0` | Contínuo, atraso moderado |
| **1000 ms** | 1130 ms | `lost=0`, `late=0` | Contínuo, **atraso alto** sem ganho em relação a 200 ms |

Leitura: 200 ms > 80 ms de variação → tudo chega dentro da janela; 1000 ms só adicionou atraso.

### Outros buffers no pipeline

- **`queue`** do GStreamer: desacopla threads (a parte de rede da parte de reprodução). Propriedades `max-size-buffers`, `max-size-bytes`, `max-size-time` e **`leaky`** (`no`, `upstream` = descarta os novos, `downstream` = descarta os antigos). Uma fila curta e `leaky=downstream` evita **acúmulo de atraso** quando o consumidor atrasa (usada no transmissor de vídeo da disciplina antes do `x264enc`).
- **Buffer do socket** (`udpsrc buffer-size`): evita perda no próprio SO em rajadas.
- **Buffer do sink** (placa de som): latência adicional; `sync=false` faz o sink exibir assim que chega (menor atraso, sem ritmo garantido).
- **Pré-carga (preroll)**: o pipeline enche os buffers antes de passar a PLAYING.

## 4.4 Perda de pacotes

**Perda:** o pacote não chega (ou chega tarde demais para ser útil — perda "efetiva").

- **Causas:** congestionamento (fila do roteador cheia descarta), erros de transmissão (Wi-Fi), buffer do receptor cheio, pacote atrasado além do jitter buffer.
- **Detecção:** buracos no **número de sequência RTP**.
- **Padrões:** perdas **isoladas** (aleatórias) × **em rajada** (*burst*), estas bem mais danosas.
- **Efeito:**
  - Áudio PCM: lacuna de exatamente a duração do pacote (~7,9 ms no L16 da disciplina) → "estalos"/cortes.
  - Vídeo comprimido: um pacote perdido corrompe um quadro **e todos os que dependem dele** (P/B) até o próximo quadro I → artefatos em blocos, "borrões" verdes/cinzas.

### Técnicas de tratamento

| Técnica | Ideia | Custo |
|---|---|---|
| **Retransmissão (ARQ, RTX/NACK)** | Receptor pede de novo; só funciona se `RTT < folga do buffer` | Latência; inútil em links com RTT alto |
| **FEC** (Forward Error Correction) | Envia redundância (ex.: XOR de pacotes, ou cópia em baixa taxa — "LBRR" do Opus) que permite reconstruir perdas | Banda extra |
| **Intercalação (interleaving)** | Espalha amostras vizinhas em pacotes diferentes → perda vira vários "furinhos" pequenos, fáceis de disfarçar | Latência |
| **PLC** (Packet Loss Concealment) | Receptor **disfarça** a lacuna: silêncio, repetir o último pacote, interpolar, extrapolar (Opus tem PLC embutido) | Só CPU |
| **Quadros-chave frequentes / intra-refresh** (vídeo) | Limita a propagação do erro | Banda |
| **SRT** | UDP com retransmissão seletiva dentro de uma janela de latência | Latência configurada |

### Diagnóstico de perdas no GStreamer (usado no `receptor.c` da disciplina)

Três mecanismos complementares do `rtpjitterbuffer`:

| Log | Origem | Significado |
|---|---|---|
| `[LOSS]` | `do-lost=TRUE` → evento downstream **`GstRTPPacketLost`** (capturado por *pad probe* no depayloader) | Pacote declarado **perdido** (não chegou dentro da janela). Traz `seqnum` e `duration`. |
| `[DROP]` | `post-drop-messages=TRUE` → mensagem de bus **`drop-msg`** | Pacote **descartado**: chegou tarde (`too-late`) ou estouro (`drop-on-latency`). Traz `reason`. |
| `[STATS]` | Propriedade **`stats`** (GstStructure) lida periodicamente | `num-pushed`, `num-lost`, `num-late`, `num-duplicates`, `avg-jitter` |

**Perda real × atraso excessivo:** com latência alta, `num-late ≈ 0` e os `[LOSS]` restantes são perda real; com latência 0, muitos `[DROP] too-late` mostram que a degradação veio do **atraso**, não da rede.

No experimento com `netem loss 30%`: `pushed=5141`, `lost=1671` → `1671 / (5141 + 1671) ≈ 24,5%` (o netem é probabilístico).

## 4.5 Emulando a rede no Linux (`tc` + `netem`)

```bash
# atraso médio 50 ms com variação ±40 ms (jitter) na interface loopback
sudo tc qdisc add dev lo root netem delay 50ms 40ms

# trocar a regra existente (em vez de add, que falha com "File exists")
sudo tc qdisc change dev lo root netem loss 30% delay 50ms 40ms

# outros: perda em rajada (correlação 25%), duplicação, reordenação, limite de banda
sudo tc qdisc change dev lo root netem loss 10% 25%
sudo tc qdisc change dev lo root netem delay 20ms reorder 25% 50%
sudo tc qdisc change dev lo root netem duplicate 5%
sudo tc qdisc change dev lo root netem rate 1mbit

# ver e REMOVER (sempre remova ao terminar: afeta todo o tráfego local)
tc qdisc show dev lo
sudo tc qdisc del dev lo root
```

O script [`scripts/netem.sh`](../scripts/netem.sh) automatiza esses comandos.

**Sem root (ou dentro de container):** simule a perda no próprio pipeline do transmissor com o elemento `identity`, entre o payloader e o `udpsink`:

```bash
gst-launch-1.0 audiotestsrc is-live=true ! audioconvert ! audioresample \
  ! audio/x-raw,format=S16BE,layout=interleaved,rate=44100,channels=2 \
  ! rtpL16pay pt=96 ! identity drop-probability=0.1 ! udpsink host=127.0.0.1 port=5000
```

Em C: `g_object_set(identity, "drop-probability", 0.1f, NULL);`. Testado com o `05_audio_rtp_rx`: com 10% de descarte, o receptor registrou `lost=61` contra `pushed=707` (≈ 8%) e uma linha `[LOSS]` por pacote perdido. A taxa medida fica abaixo da configurada, como no relatório da aula. Para atraso e jitter sem root, não há equivalente simples: use `netem`.

## 4.6 Resumo

- **Latência:** atraso total; soma de captura, codificação, rede, **jitter buffer**, decodificação e saída. < 150 ms para conversa.
- **Jitter:** variação do atraso; resolvido com **jitter buffer** (atraso proposital fixo + reordenação).
- **Buffering:** troca **latência por estabilidade**; dimensione pelo jitter máximo.
- **Perda:** detectada pelo nº de sequência; tratada por ARQ, FEC, intercalação, PLC; **buffer não recupera perda real**.
