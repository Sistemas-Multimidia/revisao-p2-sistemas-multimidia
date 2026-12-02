# Questões de revisão (com respostas)

[← Voltar ao índice](../README.md)

Tente responder antes de abrir a resposta. As questões seguem a ordem dos tópicos da prova e terminam com questões sobre pipelines e código, parecidas com a parte prática.

---

## A. Som e áudio digital

**A1.** Uma gravação de voz tem conteúdo útil até 4 kHz. Qual a menor taxa de amostragem que evita aliasing? E por que o CD usa 44,1 kHz?

<details><summary>Resposta</summary>

Pelo teorema de Nyquist, fs ≥ 2·fmax = **8 kHz**, a taxa da telefonia. O CD usa 44,1 kHz porque a audição humana vai até cerca de 20 kHz: 2 × 20 kHz = 40 kHz, e a folga até 44,1 kHz acomoda a banda de transição do filtro anti-aliasing.
</details>

**A2.** Um tom de 30 kHz é amostrado a 44,1 kHz sem filtro anti-aliasing. O que se ouve?

<details><summary>Resposta</summary>

O tom aparece "rebatido" (aliasing) em |44,1 − 30| = **14,1 kHz**, uma frequência que não existia no sinal original. Por isso há um filtro passa-baixa **antes** da amostragem.
</details>

**A3.** Calcule a taxa de bits do áudio PCM de CD e o espaço ocupado por 1 minuto.

<details><summary>Resposta</summary>

44 100 amostras/s × 16 bits × 2 canais = **1 411 200 bit/s ≈ 1,41 Mbit/s**.
1 minuto: 1 411 200 / 8 × 60 = **10 584 000 bytes ≈ 10,6 MB**. É a taxa do `rtpL16pay` usado em aula, por isso o L16 não serve para redes lentas.
</details>

**A4.** Quantos níveis tem uma quantização de 16 bits e qual a relação sinal-ruído teórica? E com 8 bits?

<details><summary>Resposta</summary>

2¹⁶ = **65 536 níveis**. SNR ≈ 6,02·N + 1,76 dB, o que dá **≈ 98 dB** com 16 bits e **≈ 50 dB** com 8 bits. Cada bit a mais acrescenta cerca de 6 dB.
</details>

**A5.** O que é PCM e o que diferencia PCM linear de μ-law/A-law (G.711)?

<details><summary>Resposta</summary>

PCM (*Pulse Code Modulation*) é a representação do sinal por amostras quantizadas, sem compressão. No **PCM linear** os níveis são igualmente espaçados. **μ-law/A-law** usam quantização **logarítmica** (*companding*): mais níveis para amplitudes baixas, onde o ouvido é mais sensível. Com isso, 8 bits por amostra têm qualidade perceptual próxima de 12–13 bits lineares. Resultado: 8 kHz × 8 bits = **64 kbit/s**.
</details>

**A6.** O que significa `format=S16BE` nas caps do transmissor da aula? Por que BE?

<details><summary>Resposta</summary>

**S**igned, **16** bits, **B**ig **E**ndian. O payload L16 do RTP (RFC 3551) é definido em *network byte order*, que é big-endian. Por isso o capsfilter antes do `rtpL16pay` força `S16BE`. Os PCs são little-endian (`S16LE`), e o `audioconvert` faz a troca.
</details>

**A7.** Compare compressão sem perdas e com perdas para áudio, com um exemplo de cada. Em que se baseia a compressão perceptual?

<details><summary>Resposta</summary>

- **Sem perdas** (FLAC, ALAC): reconstrói o sinal bit a bit, com taxa de cerca de 50–60% do original. Usa predição e codificação de entropia.
- **Com perdas** (MP3, AAC, Opus): descarta informação que o ouvido não percebe e chega a 5–10% do original ou menos.
- A compressão **perceptual** usa o **modelo psicoacústico**: limiar absoluto de audição e **mascaramento** (um som forte esconde sons próximos em frequência, o mascaramento simultâneo, e em tempo, o mascaramento temporal). O ruído de quantização é colocado onde ficará mascarado.
</details>

**A8.** Por que o Opus é mais indicado que o MP3 para streaming interativo?

<details><summary>Resposta</summary>

O Opus tem **baixa latência algorítmica** (quadros de 2,5 a 60 ms, padrão de 20 ms), taxa ajustável (6–510 kbit/s), FEC embutido e PLC no decodificador (`opusdec plc=true`). O MP3 tem atraso maior (quadros de 1152 amostras, mais o *bit reservoir*) e foi feito para arquivos, não para tempo real.
</details>

---

## B. Streaming multimídia

**B1.** Descreva a cadeia completa de um sistema de streaming ao vivo, do transmissor ao receptor.

<details><summary>Resposta</summary>

Captura → conversão/reamostragem → **codificação** → (multiplexação em contêiner) → **empacotamento** (payloader RTP) → **rede** (UDP/IP) → recepção (socket) → **jitter buffer** (reordena e absorve variação) → desempacotamento (depayloader) → (demux) → **decodificação** → conversão → **reprodução** sincronizada pelo relógio.
</details>

**B2.** Diferencie codec, contêiner e protocolo de transporte, com um exemplo de cada no projeto da aula.

<details><summary>Resposta</summary>

- **Codec** comprime a mídia: H.264 (`x264enc`); o L16 é PCM sem compressão.
- **Contêiner** organiza e intercala trilhas com timestamps: MPEG-TS (`mpegtsmux`), MP4, MKV.
- **Protocolo** leva os dados pela rede: RTP sobre UDP (`rtpL16pay` + `udpsink`), ou UDP puro carregando MPEG-TS (Parte 2 da aula).
</details>

**B3.** O que são quadros I, P e B? O que é GOP? Que efeito um GOP longo tem quando há perda de pacotes?

<details><summary>Resposta</summary>

- **I** (intra): codificado sozinho, como uma imagem JPEG. É grande e serve de ponto de entrada.
- **P**: predito a partir de quadros anteriores (só a diferença e os vetores de movimento).
- **B**: predito de quadros anteriores **e posteriores**. Exige reordenação e por isso **acrescenta latência**.
- **GOP**: sequência entre dois quadros I.
- Com perda, o erro **se propaga** pelos P/B até o próximo I. Um GOP longo deixa o defeito (blocos, "borrão") na tela por mais tempo, e o receptor que entra no meio espera mais para começar a exibir. Na aula, `key-int-max=fps` dá um quadro I por segundo.
</details>

**B4.** Para que servem `tune=zerolatency` no `x264enc` e `config-interval=-1` no `h264parse`/`rtph264pay`?

<details><summary>Resposta</summary>

- `zerolatency`: desliga quadros B e *lookahead* e usa *sliced threads*, de modo que cada quadro sai do encoder assim que entra. Isso é essencial para ao vivo.
- `config-interval=-1`: reenvia **SPS/PPS** (parâmetros de decodificação) junto de **cada** quadro IDR. Um receptor que entra depois, ou que perdeu os pacotes iniciais, consegue começar a decodificar no próximo keyframe.
</details>

**B5.** Por que o `mpegtsmux` da aula usa `alignment=7`?

<details><summary>Resposta</summary>

Um pacote TS tem **188 bytes**. 7 × 188 = **1316 bytes** por datagrama. Somando UDP (8) e IP (20), dá 1344 bytes, abaixo do MTU Ethernet de 1500 bytes, então **não há fragmentação IP**. Com fragmentação, a perda de um fragmento descartaria o datagrama inteiro.
</details>

**B6.** Streaming sob demanda (VoD) × ao vivo × interativo: que requisito de latência cada um tem e que protocolo costuma usar?

<details><summary>Resposta</summary>

- **VoD**: tolera segundos de buffer; usa HTTP/TCP com segmentos (HLS, DASH) e taxa adaptativa.
- **Ao vivo (difusão)**: de alguns segundos (HLS de baixa latência) a menos de 1 s (SRT, RTP).
- **Interativo** (voz, videoconferência): menos de 150 ms de ponta a ponta (ITU-T G.114); usa RTP/UDP, WebRTC.
</details>

**B7.** Diferencie QoS e QoE.

<details><summary>Resposta</summary>

**QoS** é medido na rede e no sistema: latência, jitter, perda, vazão. **QoE** é a qualidade **percebida** pelo usuário: travamentos, tempo de início, nitidez, sincronia labial, medida por notas MOS. Uma QoS boa favorece a QoE, mas a QoE depende também do codec, do buffer, do PLC etc.
</details>

---

## C. UDP e RTP

**C1.** Por que streaming ao vivo usa UDP e não TCP?

<details><summary>Resposta</summary>

O TCP **retransmite** e entrega **em ordem**. Um pacote perdido bloqueia todos os seguintes (*head-of-line blocking*) até a retransmissão chegar, um RTT ou mais depois, quando o dado já perdeu o prazo de reprodução. O controle de congestionamento do TCP também reduz a taxa bruscamente. O UDP entrega o que chega, sem esperar, e a aplicação decide o que fazer com a perda (PLC, FEC). Além disso, o UDP tem cabeçalho de 8 bytes contra 20+ do TCP e permite **multicast**.
</details>

**C2.** Se o UDP já entrega os dados, o que o RTP acrescenta? Cite os campos do cabeçalho e para que servem.

<details><summary>Resposta</summary>

O RTP (12 bytes fixos) acrescenta:

- **Número de sequência** (16 bits): detecta perda e reordenação.
- **Timestamp** (32 bits, no relógio da mídia): reprodução no ritmo certo, cálculo de jitter e sincronia.
- **SSRC**: identifica a fonte.
- **PT** (*payload type*): identifica o formato da carga.
- **Marker**: fim de quadro de vídeo ou início de rajada de voz.
- **V, P, X, CC/CSRC**: versão, preenchimento, extensão, fontes contribuintes (mixers).

O RTP **não** garante entrega nem QoS: ele só fornece a informação para o receptor lidar com os problemas.
</details>

**C3.** Um fluxo de voz G.711 envia pacotes de 20 ms. De quanto aumenta o timestamp RTP a cada pacote? E num vídeo de 25 fps?

<details><summary>Resposta</summary>

- Áudio: relógio de 8000 Hz × 0,020 s = **160** por pacote.
- Vídeo: relógio de 90 000 Hz / 25 = **3600** por quadro. Todos os pacotes de um mesmo quadro têm o **mesmo** timestamp, e o último leva marker = 1.
</details>

**C4.** Calcule a taxa na camada IP de um fluxo G.711 com pacotes de 20 ms.

<details><summary>Resposta</summary>

Carga: 64 000 bit/s × 0,02 s = 1280 bits = **160 bytes**. Cabeçalhos: IP 20 + UDP 8 + RTP 12 = **40 bytes**. São 200 bytes por pacote × 50 pacotes/s = 10 000 B/s = **80 kbit/s**: 25% de *overhead* sobre os 64 kbit/s. Pacotes menores reduzem a latência, mas aumentam o *overhead*.
</details>

**C5.** No transmissor da aula, quantas amostras cabem num pacote L16 e quantos pacotes por segundo são enviados? (MTU do `rtpL16pay` = 1400 B)

<details><summary>Resposta</summary>

Carga = 1400 − 12 (RTP) = 1388 bytes. Cada amostra estéreo S16 ocupa 4 bytes, então cabem 347 amostras ≈ **7,9 ms** de áudio por pacote, e 44 100 / 347 ≈ **127 pacotes/s**.
</details>

**C6.** O que são os *payload types* 0, 8 e 96? Por que o receptor da aula precisa de `caps` no `udpsrc`?

<details><summary>Resposta</summary>

0 = PCMU e 8 = PCMA são **estáticos**, definidos na RFC 3551. A faixa 96–127 é **dinâmica**: o significado é combinado fora do RTP, normalmente por **SDP** (via RTSP, SIP ou WebRTC). Como a aula não usa sinalização, o receptor declara no `udpsrc` as caps que o SDP traria: `encoding-name`, `clock-rate`, `channels`, `payload`. Sem elas, o depayloader não sabe interpretar os pacotes.
</details>

**C7.** Para que serve o RTCP? Que informação os relatórios SR e RR levam?

<details><summary>Resposta</summary>

O RTCP é o protocolo de controle que acompanha o RTP, numa porta separada (normalmente RTP+1) e limitado a cerca de 5% da banda. O **SR** (*Sender Report*) leva o horário NTP associado a um timestamp RTP, que permite **sincronizar áudio e vídeo**, além de pacotes e bytes enviados. O **RR** (*Receiver Report*) leva a fração perdida, o total perdido, o maior número de sequência recebido, o **jitter** e o atraso desde o último SR, o que permite calcular o RTT. O transmissor pode usar isso para adaptar a taxa.
</details>

**C8.** Escreva a fórmula do jitter da RFC 3550 e explique o 1/16.

<details><summary>Resposta</summary>

D(i−1, i) = (Rᵢ − Rᵢ₋₁) − (Sᵢ − Sᵢ₋₁), a diferença entre os intervalos de chegada e de envio.
J ← J + (|D| − J) / 16.
É uma **média móvel exponencial**: o fator 1/16 suaviza o ruído, de modo que um único pacote atípico mexe pouco na estimativa, e ainda acompanha mudanças.
</details>

**C9.** Onde entram SDP, RTSP e SIP em relação ao RTP?

<details><summary>Resposta</summary>

São **sinalização**, que não transporta mídia. O **SDP** descreve a sessão (endereços, portas, codecs, PT, clock-rate). O **RTSP** controla o fluxo, como um "controle remoto" (DESCRIBE, SETUP, PLAY, PAUSE, TEARDOWN). O **SIP** estabelece chamadas (INVITE...). A mídia em si vai por RTP/RTCP.
</details>

---

## D. Latência, jitter, buffering e perda

**D1.** Liste os componentes da latência de ponta a ponta e estime o total para: captura 20 ms, codificação 30 ms, rede 50 ms, jitter buffer 100 ms, decodificação 10 ms, exibição 16 ms. Serve para conversa?

<details><summary>Resposta</summary>

20 + 30 + 50 + 100 + 10 + 16 = **226 ms**. Passa dos **150 ms** recomendados pela ITU-T G.114 para conversa natural. O maior item controlável é o jitter buffer: com 30 ms, o total cairia para 156 ms. Outras opções são codificação mais rápida e quadros de áudio menores.
</details>

**D2.** Defina jitter. Os atrasos de uma rede variam entre 40 e 120 ms. Qual deve ser a profundidade mínima do jitter buffer?

<details><summary>Resposta</summary>

Jitter é a **variação** do atraso entre pacotes. O buffer precisa absorver a diferença entre o atraso máximo e o mínimo: 120 − 40 = **80 ms**. Um buffer menor descarta pacotes como atrasados ("late"/"too-late"); um maior só acrescenta latência.
</details>

**D3.** No experimento da aula, latência 0 gerou muitos `[LOSS]`/`[DROP]`, 200 ms resultou em `lost=0` com latência total de 330 ms, e 1000 ms deu 1130 ms de latência total. Interprete.

<details><summary>Resposta</summary>

Com **0 ms**, qualquer variação faz o pacote chegar depois do instante de reprodução, e ele é descartado como atrasado, **embora não tenha sido perdido na rede**. Com **200 ms**, a folga absorve o jitter (`lost=0`), ao custo de 200 ms a mais. Os 330 ms totais incluem os buffers do resto do pipeline. Com **1000 ms**, a qualidade não melhora e a latência fica alta. É o compromisso **latência × robustez**, e o tamanho ideal acompanha o jitter real.
</details>

**D4.** Um jitter buffer maior recupera pacotes perdidos na rede? Justifique.

<details><summary>Resposta</summary>

**Não.** Ele só espera mais tempo pelos pacotes **atrasados**. Um pacote **perdido** nunca chega. No teste com `netem loss 30%`, a perda (≈ 24,5% medida) continuou alta com qualquer latência. Perda real se trata com ARQ, FEC, intercalação ou PLC.
</details>

**D5.** Compare ARQ, FEC, intercalação e PLC.

<details><summary>Resposta</summary>

- **ARQ** (retransmissão): recupera exatamente o dado, mas custa pelo menos um RTT. Serve quando há tempo (SRT, RTP com NACK/RTX).
- **FEC**: redundância enviada antes (XOR, Reed-Solomon, ou a redundância do Opus). Recupera sem esperar, mas gasta banda e falha em rajadas longas.
- **Intercalação**: espalha amostras vizinhas por pacotes diferentes. Uma perda vira várias lacunas pequenas, mais fáceis de esconder, mas aumenta a latência.
- **PLC** (*Packet Loss Concealment*): o receptor **disfarça** a lacuna repetindo ou interpolando o último trecho (ex.: `opusdec plc=true`). Não gasta banda, mas só funciona para perdas curtas.
</details>

**D6.** Diferencie as mensagens `[LOSS]`, `[DROP]` e `[STATS]` do receptor da aula e diga de onde vem cada uma.

<details><summary>Resposta</summary>

- `[LOSS]`: evento downstream **`GstRTPPacketLost`**, emitido pelo `rtpjitterbuffer` com `do-lost=TRUE` e capturado por um *pad probe*. O pacote não chegou dentro da janela.
- `[DROP]`: mensagem de bus **`drop-msg`** (`post-drop-messages=TRUE`). O pacote chegou, mas tarde demais (`too-late`) ou estourou a latência.
- `[STATS]`: propriedade **`stats`** lida periodicamente: `num-pushed`, `num-lost`, `num-late`, `num-duplicates`, `avg-jitter`.
</details>

**D7.** Com `netem loss 30%`, a aula mediu `pushed=5141` e `lost=1671`. Qual a taxa de perda medida e por que difere de 30%?

<details><summary>Resposta</summary>

1671 / (5141 + 1671) = 1671 / 6812 ≈ **24,5%**. O netem é **probabilístico**: 30% é a probabilidade por pacote, não uma cota exata. Além disso, pacotes perdidos no início, antes do primeiro recebido, ou no fim não são contados pelo jitter buffer. Um teste deste repositório com `identity drop-probability=0.1` mediu cerca de 8%, também abaixo do configurado.
</details>

**D8.** Por que a fila antes do encoder no transmissor de vídeo da aula é `queue max-size-buffers=3 leaky=downstream`?

<details><summary>Resposta</summary>

Se o encoder atrasar, uma fila grande acumularia quadros velhos e a **latência cresceria sem limite**. Com no máximo 3 buffers e `leaky=downstream`, os quadros **mais antigos** são descartados e o vídeo continua "ao vivo", trocando fluidez por atualidade.
</details>

---

## E. Pipelines GStreamer

**E1.** O que são elementos, pads, caps e bins? Diferencie pads *always*, *sometimes* e *request*.

<details><summary>Resposta</summary>

- **Elemento**: bloco de processamento (fonte, filtro, sink).
- **Pad**: porta de entrada (sink) ou saída (src).
- **Caps**: descrição do formato que um pad aceita ou produz (`video/x-raw,width=640...`).
- **Bin**: contêiner de elementos. O pipeline é um bin com relógio e bus.
- Pads **always** existem desde a criação (`videoconvert`). Pads **sometimes** surgem quando os dados revelam o conteúdo (`decodebin`, `tsdemux`, `rtpbin`) e se ligam no sinal `pad-added`. Pads **request** são pedidos sob demanda (`tee`, muxers, `compositor`).
</details>

**E2.** Descreva os quatro estados de um elemento. Por que uma fonte ao vivo retorna `NO_PREROLL` ao ir para PAUSED?

<details><summary>Resposta</summary>

- **NULL**: nada alocado.
- **READY**: recursos abertos (dispositivo, socket), sem fluxo de dados.
- **PAUSED**: *preroll*; o primeiro buffer chega aos sinks, que ficam prontos mas parados.
- **PLAYING**: o relógio corre e os dados fluem.

Uma fonte **ao vivo** (câmera, microfone, `udpsrc`, `is-live=true`) não pode produzir dados "adiantados" sem o relógio correr, então não há preroll e o retorno é `GST_STATE_CHANGE_NO_PREROLL`.
</details>

**E3.** Para que serve o bus? Cite três tipos de mensagem tratados nos exemplos.

<details><summary>Resposta</summary>

O bus leva mensagens das threads de streaming para a thread da aplicação (o main loop) de forma segura. Exemplos: `ERROR` (encerrar), `EOS` (fim), `STATE_CHANGED`, `ELEMENT` (`GstUDPSrcTimeout`, `drop-msg`), `WARNING`, `LATENCY`.
</details>

**E4.** Por que cada ramo depois de um `tee` precisa de uma `queue`?

<details><summary>Resposta</summary>

O `tee` empurra o mesmo buffer para todos os ramos **na mesma thread**. Se um ramo bloquear, como um sink esperando o relógio no preroll, os outros também param e o pipeline pode travar. A `queue` cria uma **thread nova** para o ramo e desacopla os ramos.
</details>

**E5.** Por que `udpsink sync=false async=false` no transmissor?

<details><summary>Resposta</summary>

- `sync=false`: envia assim que o buffer chega, sem esperar o timestamp no relógio. A fonte ao vivo já impõe o ritmo, e esperar só somaria latência.
- `async=false`: o sink não segura a transição para PAUSED esperando preroll, o que evita travar a mudança de estado de um pipeline ao vivo.
</details>

**E6.** Um programa grava MP4, o usuário aperta Ctrl+C e o arquivo não abre. Qual a causa e a correção?

<details><summary>Resposta</summary>

O `mp4mux` escreve o índice (átomo `moov`) só ao receber **EOS**. Matar o programa ou ir direto para NULL deixa o arquivo sem índice. Correção: no Ctrl+C, `gst_element_send_event(pipeline, gst_event_new_eos())`, esperar `GST_MESSAGE_EOS` no bus e só então mudar para NULL. No terminal, `gst-launch-1.0 -e`. Ver o exemplo 10.
</details>

**E7.** O que está errado neste receptor? `udpsrc port=5000 ! rtpL16depay ! autoaudiosink`

<details><summary>Resposta</summary>

1. Falta `caps` no `udpsrc` (`application/x-rtp,media=audio,clock-rate=44100,encoding-name=L16,encoding-params=(string)2,channels=2,payload=96`).
2. Não há `rtpjitterbuffer`: sem reordenação, qualquer jitter vira estalo.
3. Faltam `audioconvert ! audioresample` antes do sink, que pode não aceitar S16BE a 44,1 kHz.
</details>

**E8.** O que está errado neste transmissor de vídeo? `v4l2src ! x264enc ! rtph264pay ! udpsink host=10.0.0.2 port=5004`

<details><summary>Resposta</summary>

1. Falta `videoconvert` (e talvez `videoscale`/`videorate` + capsfilter): a câmera costuma entregar YUY2/MJPEG e o `x264enc` quer I420. O resultado seria *not-negotiated*.
2. O `x264enc` sem `tune=zerolatency` usa quadros B e *lookahead*, o que dá segundos de atraso.
3. O `rtph264pay` sem `config-interval=-1` deixa o receptor que entra depois sem SPS/PPS.
4. O `udpsink` sem `sync=false` acrescenta latência.
</details>

**E9.** Monte o pipeline (`gst-launch`) que recebe o MPEG-TS da aula na porta 5000 e mostra o vídeo.

<details><summary>Resposta</summary>

```
udpsrc port=5000 caps="video/mpegts,systemstream=true,packetsize=188" buffer-size=2097152
  ! queue ! tsdemux ! queue ! h264parse ! avdec_h264 ! videoconvert ! autovideosink sync=false
```

Em C, o `tsdemux → queue` é ligado no `pad-added` (exemplo 09).
</details>

**E10.** Como trocar o codec do transmissor de áudio da aula de L16 para Opus? O que muda no receptor?

<details><summary>Resposta</summary>

- **TX**: `... audioconvert ! audioresample ! audio/x-raw,rate=48000,channels=2 ! opusenc bitrate=64000 ! rtpopuspay pt=96 ! udpsink`.
- **RX**: caps `application/x-rtp,media=audio,clock-rate=48000,encoding-name=OPUS,payload=96` e, depois do jitter buffer, `rtpopusdepay ! opusdec plc=true ! audioconvert ! audioresample ! autoaudiosink`.

A taxa cai de cerca de 1,4 Mbit/s para 64 kbit/s. O exemplo 04/05 faz isso com o argumento `opus`.
</details>
