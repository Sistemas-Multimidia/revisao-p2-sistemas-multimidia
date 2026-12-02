# 1. Som e áudio digital: amostragem, PCM e compressão

[← Voltar ao índice](../README.md)

## 1.1 Som analógico

- **Som** é uma onda de pressão mecânica (longitudinal) que se propaga num meio (ar, água, sólido). Não se propaga no vácuo.
- Grandezas principais:
  - **Frequência** (Hz): ciclos por segundo; percebida como **altura** (grave/agudo). Audição humana: **~20 Hz a ~20 kHz**. A voz humana concentra energia útil entre ~300 Hz e ~3,4 kHz (faixa da telefonia).
  - **Amplitude**: intensidade da variação de pressão; percebida como **volume**. Medida em **decibéis (dB)**, escala logarítmica.
  - **Timbre**: combinação de harmônicos que distingue dois instrumentos tocando a mesma nota.
- Um **microfone** converte pressão em tensão elétrica (sinal analógico: contínuo no tempo e na amplitude). Um **alto-falante** faz o inverso.

## 1.2 Digitalização: do analógico ao digital

A conversão A/D (ADC) tem três etapas:

```
sinal analógico ──► [filtro anti-aliasing] ──► AMOSTRAGEM ──► QUANTIZAÇÃO ──► CODIFICAÇÃO (bits) ──► PCM
   contínuo                passa-baixa          discreto no      discreto na       palavra binária
                                                tempo            amplitude         por amostra
```

### Amostragem (discretização no tempo)

- Medir o valor do sinal em intervalos regulares. **Taxa de amostragem `fs`** = amostras por segundo (Hz). Período `Ts = 1/fs`.
- **Teorema de Nyquist–Shannon:** para reconstruir um sinal com componente máxima `fmax`, é preciso `fs > 2 · fmax`. A metade da taxa (`fs/2`) é a **frequência de Nyquist**.
- **Aliasing:** se o sinal tiver frequências acima de `fs/2`, elas "dobram" e aparecem como frequências falsas mais baixas. Por isso usa-se um **filtro passa-baixa anti-aliasing** antes do ADC.
  - Exemplo: `fs = 8 kHz` (Nyquist = 4 kHz). Um tom de 5 kHz aparece como `8 − 5 = 3 kHz`.
- Taxas usuais:

| Taxa | Uso | Por quê |
|---|---|---|
| 8 kHz | Telefonia (G.711) | Voz até ~3,4 kHz < 4 kHz |
| 16 kHz | Voz "wideband" (VoIP) | Voz até ~7 kHz |
| 44,1 kHz | CD de áudio | Cobre 20 kHz com margem para o filtro |
| 48 kHz | Vídeo, broadcast, Opus | Padrão profissional/vídeo |
| 96/192 kHz | Produção de áudio | Margem para processamento |

### Quantização (discretização na amplitude)

- Cada amostra é arredondada para um entre `2^N` níveis, onde **N = profundidade de bits** (bit depth).
  - 8 bits → 256 níveis; 16 bits → 65.536 níveis; 24 bits → 16.777.216 níveis.
- **Erro (ruído) de quantização:** diferença entre o valor real e o nível escolhido, no máximo `±Δ/2` (Δ = passo de quantização).
- **Relação sinal-ruído de quantização:** `SNR ≈ 6,02 · N + 1,76 dB` (senoide em escala cheia). Regra prática: **~6 dB por bit**.
  - 8 bits ≈ 50 dB; 16 bits ≈ 98 dB; 24 bits ≈ 146 dB.
- **Quantização uniforme** (passos iguais) × **não uniforme / companding** (passos menores para amplitudes baixas). A telefonia G.711 usa **μ-law** (EUA/Japão) ou **A-law** (Europa/Brasil): 8 bits com qualidade próxima de ~13–14 bits lineares para voz.
- **Clipping:** amplitude acima do máximo representável é cortada → distorção forte.

### Codificação

Cada nível quantizado vira uma palavra binária. O resultado é o **PCM**.

## 1.3 PCM (Pulse Code Modulation)

- **PCM linear (LPCM):** sequência de amostras quantizadas uniformemente, **sem compressão**. É o formato "cru" (raw) do áudio digital: WAV e CD guardam PCM.
- Parâmetros que definem um fluxo PCM:
  1. **Taxa de amostragem** (ex.: 44100 Hz)
  2. **Profundidade/formato da amostra** (ex.: 16 bits com sinal)
  3. **Número de canais** (1 = mono, 2 = estéreo)
  4. **Ordem dos bytes (endianness):** *little-endian* (LE, PCs x86/WAV) ou *big-endian* (BE, "ordem de rede")
  5. **Layout:** *interleaved* (L R L R …) ou *non-interleaved* (planar)
- **Taxa de bits do PCM:**

```
bitrate = fs × N × canais
```

| Exemplo | Cálculo | Resultado |
|---|---|---|
| CD (44,1 kHz, 16 bits, estéreo) | 44100 × 16 × 2 | **1.411.200 bit/s ≈ 1411 kbps ≈ 176,4 kB/s** |
| Telefonia G.711 (8 kHz, 8 bits, mono) | 8000 × 8 × 1 | **64 kbps** |
| 48 kHz, 16 bits, estéreo | 48000 × 16 × 2 | 1536 kbps |
| 1 minuto de áudio de CD | 176.400 B/s × 60 | ≈ 10,6 MB |

- **Frame de áudio** (no sentido PCM) = uma amostra de cada canal. 16 bits estéreo → 4 bytes por frame.

### PCM no GStreamer

O tipo de mídia é `audio/x-raw` com os campos acima nos *caps*:

```
audio/x-raw, format=S16LE, layout=interleaved, rate=44100, channels=2
```

| `format` | Significado |
|---|---|
| `S16LE` / `S16BE` | inteiro com sinal, 16 bits, little/big-endian |
| `U8` | inteiro sem sinal, 8 bits |
| `S24LE`, `S32LE` | 24/32 bits |
| `F32LE` | ponto flutuante 32 bits (formato interno de muitos efeitos) |

- `audioconvert` converte formato/canais/endianness; `audioresample` converte a taxa de amostragem.
- **No trabalho da disciplina** o transmissor força `S16BE, 44100 Hz, 2 canais` com um `capsfilter`, porque o payload RTP **L16** (RFC 3551) exige PCM 16 bits **big-endian** (ordem de rede). Ver [`03-udp-e-rtp.md`](03-udp-e-rtp.md).

## 1.4 Compressão de áudio

**Por que comprimir?** PCM de CD custa ~1,4 Mbps. Para armazenamento e, principalmente, **transmissão** (banda limitada, custo, congestionamento), é preciso reduzir a taxa.

### Sem perdas (lossless)

- O sinal decodificado é **bit a bit idêntico** ao original.
- Técnicas: predição linear (prevê a amostra pelas anteriores e codifica só o **resíduo**) + codificação de entropia (Rice/Huffman).
- Taxa típica: **~50–60%** do PCM.
- Exemplos: **FLAC**, ALAC, WavPack, APE.
- Uso: arquivamento, produção, quando a fidelidade é obrigatória.

### Com perdas (lossy) — codificação perceptual

- Descarta informação que o ouvido **não percebe**, com base em um **modelo psicoacústico**:
  - **Limiar absoluto de audição:** sons muito fracos (sobretudo em frequências extremas) não são ouvidos.
  - **Mascaramento em frequência (simultâneo):** um som forte esconde sons mais fracos em frequências próximas.
  - **Mascaramento temporal:** um som forte esconde sons fracos logo antes (pré) e logo depois (pós) dele.
- Pipeline típico do codificador: janela de tempo → **transformada** (MDCT/banco de filtros) para o domínio da frequência → modelo psicoacústico decide quantos bits cada banda merece (**alocação de bits / quantização**) → codificação de entropia.
- Taxas típicas: MP3 128 kbps (~11:1 em relação ao CD), AAC 96–128 kbps, **Opus 6–510 kbps** (voz ~16–32 kbps; música ~64–128 kbps).

| Codec | Tipo | Observações |
|---|---|---|
| **G.711** (PCMU/PCMA) | "compressão" logarítmica (μ/A-law) | 64 kbps, latência mínima, telefonia |
| **ADPCM** (G.722, G.726) | diferencial adaptativo | Codifica a diferença entre amostras |
| **MP3** (MPEG-1 Layer III) | perceptual | Popularizou a música digital |
| **AAC** | perceptual | Sucessor do MP3; MP4, streaming, broadcast |
| **Vorbis** | perceptual | Aberto (Ogg/WebM) |
| **Opus** | híbrido (SILK para voz + CELT para música) | Aberto, **baixa latência** (quadros de 2,5–60 ms, padrão 20 ms), usado em WebRTC/VoIP; trabalha a 48 kHz |
| **FLAC** | sem perdas | ~50–60% do PCM |

### Trade-offs da compressão (importante para streaming)

- **Taxa × qualidade:** menor bitrate → mais artefatos.
- **Latência algorítmica:** o codificador precisa juntar um quadro (frame) de amostras antes de codificar (ex.: Opus 20 ms; AAC ~20–40 ms ou mais). PCM tem latência algorítmica ~0.
- **Complexidade (CPU)** de codificar/decodificar.
- **Robustez a perdas:** em PCM, perder um pacote = perder exatamente aquele trecho. Em codecs com predição entre quadros, um erro pode se propagar; codecs para tempo real (Opus) têm **PLC** (ocultação de perda) e **FEC** embutidos.

## 1.5 Contas rápidas (caem em prova)

1. **Quantos bytes ocupa 10 s de áudio PCM 48 kHz, 16 bits, mono?** `48000 × 2 B × 1 × 10 = 960.000 B ≈ 0,96 MB`.
2. **Qual a maior frequência representável com fs = 22,05 kHz?** `fs/2 = 11,025 kHz`.
3. **Taxa de compressão de um MP3 a 128 kbps em relação ao CD?** `1411,2 / 128 ≈ 11:1`.
4. **SNR teórica com 12 bits?** `6,02 × 12 + 1,76 ≈ 74 dB`.
5. **Duração de áudio num pacote RTP L16 com 1388 bytes de payload (44,1 kHz, estéreo, 16 bits)?** `1388 / 4 = 347 frames → 347 / 44100 ≈ 7,9 ms` (≈ 127 pacotes/s — coerente com os ~250 pacotes a cada 2 s medidos no [relatório da disciplina](https://github.com/Sistemas-Multimidia/streaming_with_gstreamer/blob/main/relatorio_experimentos.md)).
6. **Mesmo áudio em Opus a 64 kbps:** economia de `1 − 64/1411 ≈ 95%` da banda.

## 1.6 Resumo em uma frase por conceito

- **Amostragem:** quantas vezes por segundo medimos (tempo). Limite: Nyquist (`fs > 2·fmax`).
- **Quantização:** com quantos níveis medimos (amplitude). Qualidade: ~6 dB por bit.
- **PCM:** amostras quantizadas sem compressão; bitrate = `fs × bits × canais`.
- **Compressão sem perdas:** reversível, ~2:1. **Com perdas:** modelo psicoacústico, ~10:1 ou mais, introduz latência algorítmica.
