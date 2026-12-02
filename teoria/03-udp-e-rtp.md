# 3. Protocolos UDP e RTP

[← Voltar ao índice](../README.md)

## 3.1 Onde ficam na pilha

```
┌────────────────────────────────────────────┐
│ Aplicação: mídia codificada (Opus, H.264…) │
├────────────────────────────────────────────┤
│ RTP  (+ RTCP para controle)                │  ← "camada" de tempo real, roda sobre UDP
├────────────────────────────────────────────┤
│ UDP                                        │  ← transporte
├────────────────────────────────────────────┤
│ IP                                         │  ← rede
└────────────────────────────────────────────┘
Cabeçalhos: IPv4 20 B + UDP 8 B + RTP 12 B = 40 B de overhead por pacote
```

## 3.2 UDP (User Datagram Protocol — RFC 768)

**Cabeçalho de 8 bytes:** porta de origem (16 bits), porta de destino (16), comprimento (16), checksum (16).

| Característica | UDP | TCP |
|---|---|---|
| Conexão | **Não** (sem handshake) | Sim (3-way handshake) |
| Confiabilidade | **Não** garante entrega | Retransmite perdas |
| Ordem | **Não** garante | Entrega em ordem |
| Controle de congestionamento/fluxo | Não | Sim |
| Unidade | Datagrama (mensagem) | Fluxo de bytes |
| Cabeçalho | 8 bytes | 20+ bytes |
| Multicast/broadcast | **Sim** | Não |

### Por que UDP para mídia em tempo real?

- **Um dado atrasado é inútil:** se um pedaço de áudio chega depois do instante em que deveria tocar, retransmiti-lo não adianta. TCP retransmitiria e **bloquearia** os pacotes seguintes até o perdido chegar (*head-of-line blocking*), gerando travamentos e aumento de latência.
- O controle de congestionamento do TCP reduz a taxa bruscamente; a mídia prefere manter ritmo constante e degradar suavemente.
- Menor overhead e suporte a **multicast**.
- Consequência: **a aplicação** (ou o RTP + jitter buffer) precisa lidar com **perda, duplicação, reordenação e jitter**.

> TCP/HTTP é preferido em streaming **sob demanda** (HLS/DASH), onde é possível manter segundos de buffer e a confiabilidade compensa.

## 3.3 RTP (Real-time Transport Protocol — RFC 3550)

O UDP só entrega bytes. O **RTP** adiciona a informação que a mídia em tempo real precisa: **que tipo de mídia é, em que ordem veio e em que instante deve ser tocada**. O RTP **não** garante entrega, não reserva banda e não retransmite: ele fornece os dados para que o receptor detecte e trate esses problemas.

### Cabeçalho RTP (12 bytes fixos)

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|V=2|P|X|  CC   |M|     PT      |       número de sequência     |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                           timestamp                           |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                 SSRC (identificador da fonte)                 |
+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+=+
|            CSRC (0 a 15 itens, 32 bits cada)                  |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

| Campo | Bits | Função |
|---|---|---|
| **V** (versão) | 2 | Sempre 2 |
| **P** (padding) | 1 | Há bytes de preenchimento no fim |
| **X** (extensão) | 1 | Há cabeçalho de extensão |
| **CC** (CSRC count) | 4 | Quantos CSRC seguem |
| **M** (marker) | 1 | Marca evento significativo (ex.: **último pacote de um quadro de vídeo**; início de rajada de fala) |
| **PT** (payload type) | 7 | **Formato da mídia** (codec) |
| **Número de sequência** | 16 | +1 a cada pacote; detecta **perda** e **reordenação**. Começa aleatório. |
| **Timestamp** | 32 | Instante de amostragem do 1º byte do payload, em unidades do **clock-rate**; permite **reproduzir no ritmo certo**, calcular jitter e **sincronizar**. Começa aleatório. |
| **SSRC** | 32 | Identifica a fonte do fluxo (aleatório, único na sessão) |
| **CSRC** | 32 cada | Fontes que contribuíram (ex.: mixer de áudio de uma conferência) |

**Número de sequência × timestamp:** a sequência conta **pacotes**; o timestamp conta **tempo de mídia**. Vários pacotes podem ter o mesmo timestamp (um quadro de vídeo grande quebrado em vários pacotes RTP). Em silêncio suprimido, a sequência continua e o timestamp salta.

### Payload type (PT) e clock-rate

- **Estáticos** (RFC 3551), exemplos:

| PT | Formato | Clock-rate | Canais |
|---|---|---|---|
| 0 | PCMU (G.711 μ-law) | 8000 | 1 |
| 8 | PCMA (G.711 A-law) | 8000 | 1 |
| 10 | **L16** | 44100 | 2 |
| 11 | **L16** | 44100 | 1 |
| 14 | MPA (MP3/MPEG áudio) | 90000 | — |
| 26 | JPEG | 90000 | — |
| 33 | MP2T (MPEG-TS) | 90000 | — |

- **Dinâmicos: 96–127.** O significado é combinado fora do RTP (SDP, ou "na mão" — no trabalho usamos **PT 96** e configuramos os mesmos caps nos dois lados).
- **Clock-rate:** áudio = taxa de amostragem (44100, 48000 para Opus, 8000 para G.711); **vídeo = 90000 Hz**.

### Cálculo do incremento do timestamp

```
incremento = clock-rate × duração do pacote
```

- Áudio L16, 44,1 kHz, pacotes de 347 amostras/canal → timestamp avança **347** por pacote.
- Opus a 48 kHz, quadros de 20 ms → `48000 × 0,02 = 960` por pacote.
- Vídeo a 25 fps → `90000 / 25 = 3600` por quadro (todos os pacotes do mesmo quadro têm o mesmo timestamp; o último tem **M=1**).
- G.711 com pacotes de 20 ms → `8000 × 0,02 = 160` amostras = 160 bytes de payload.

### L16 (o payload do trabalho de áudio)

- PCM linear de **16 bits com sinal, big-endian (ordem de rede)** — RFC 3551. Por isso o transmissor força `format=S16BE` antes do `rtpL16pay`.
- Caps RTP que o receptor precisa declarar (do `receptor.c` da disciplina):

```
application/x-rtp, media=audio, clock-rate=44100, encoding-name=L16,
                   encoding-params=2, channels=2, payload=96
```

### Payloader e depayloader

- **Payloader (`rtpXXXpay`):** fatia a mídia em pacotes que cabem no MTU (propriedade `mtu`, padrão 1400) e preenche o cabeçalho RTP. Em H.264 (`rtph264pay`), NAL units grandes são fragmentadas (**FU-A**) e pequenas podem ser agregadas (**STAP-A**).
- **Depayloader (`rtpXXXdepay`):** reconstrói a mídia a partir dos pacotes.

## 3.4 RTCP (RTP Control Protocol)

Protocolo **companheiro** do RTP, enviado periodicamente (por convenção na porta **RTP + 1**; ex.: RTP 5000, RTCP 5001), usando no máximo ~**5% da banda** da sessão.

| Pacote | Quem envia | Conteúdo |
|---|---|---|
| **SR** (Sender Report) | Transmissor | Relação **timestamp RTP ↔ relógio de parede (NTP)**, pacotes e bytes enviados → permite **sincronizar áudio e vídeo (lip-sync)** |
| **RR** (Receiver Report) | Receptor | **Fração perdida**, perdas acumuladas, maior seq. recebida, **jitter entre chegadas**, atraso desde o último SR (→ **RTT**) |
| SDES | Ambos | Descrição da fonte (CNAME…) |
| BYE | Ambos | Saída da sessão |
| APP | Ambos | Específico da aplicação |

No GStreamer, RTCP é tratado pelo `rtpbin` (que já inclui `rtpjitterbuffer`, sessões e sincronização). No trabalho usamos apenas RTP "puro" (sem RTCP), o que é suficiente para um fluxo único.

### Jitter calculado pelo RTP (RFC 3550, §6.4.1)

Para dois pacotes `i` e `j`, com `S` = timestamp RTP (envio) e `R` = instante de chegada (na mesma unidade):

```
D(i,j) = (Rj − Ri) − (Sj − Si)          ← variação do tempo de trânsito
J = J + ( |D(i−1,i)| − J ) / 16         ← média móvel suavizada (ganho 1/16)
```

## 3.5 Protocolos relacionados

- **SDP** (Session Description Protocol): texto que descreve a sessão (IP, portas, PT, codec, clock-rate). Ex.: `m=audio 5000 RTP/AVP 96` + `a=rtpmap:96 L16/44100/2`. É o que dispensaria configurar os caps "na mão".
- **RTSP:** controle tipo "controle remoto" (DESCRIBE, SETUP, PLAY, PAUSE, TEARDOWN); a mídia vai em RTP.
- **SIP:** sinalização de chamadas VoIP (a mídia vai em RTP).
- **SRTP:** RTP com criptografia e autenticação (usado no WebRTC).

## 3.6 Resumo

- **UDP:** sem conexão, sem garantias, 8 bytes de cabeçalho, rápido; ideal para tempo real porque **dado atrasado é dado inútil**.
- **RTP** (12 bytes) acrescenta **PT** (o quê), **sequência** (ordem/perda), **timestamp** (quando) e **SSRC** (quem). Não garante nada sozinho.
- **RTCP** dá retorno de qualidade (perda, jitter, RTT) e permite sincronizar fluxos.
- Receptor RTP/UDP precisa conhecer os **caps** (PT, encoding-name, clock-rate, canais), pois o UDP não transporta essa descrição.
