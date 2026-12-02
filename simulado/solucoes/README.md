# Soluções do simulado

[← Voltar aos enunciados](../README.md)

Tente cada questão antes de ler a solução. Cada arquivo compila sozinho, sem avisos, e foi testado (veja [Como testar](#como-testar)).

| Questão | Solução | Como foi montado | Ponto central |
|---|---|---|---|
| 1 | [`q1_rx_audio_teclado.c`](q1_rx_audio_teclado.c) | elemento a elemento | `GIOChannel` no stdin dentro do `GMainLoop` |
| 2 | [`q2_av_tx.c`](q2_av_tx.c), [`q2_av_rx.c`](q2_av_rx.c) | `gst_parse_launch` | duas cadeias no mesmo pipeline, `gst_bin_get_by_name` |
| 3 | [`q3_rx_video_osd.c`](q3_rx_video_osd.c) | `gst_parse_launch` | `textoverlay` + estatísticas do jitter buffer + probe |
| 4 | [`q4_tx_video_teclado.c`](q4_tx_video_teclado.c) | elemento a elemento | propriedades que mudam em PLAYING, probe de taxa |
| 5 | [`q5_rx_audio_grava.c`](q5_rx_audio_grava.c) | elemento a elemento | `tee` antes do decoder, EOS para fechar o arquivo |

Duas formas de montar aparecem de propósito. **`gst_parse_launch` é a mais rápida na prova**: teste a linha com `gst-launch-1.0`, cole no C e dê nome (`name=`) aos elementos que precisar acessar depois. A montagem elemento a elemento dá mais controle (pads, probes, erros por elemento).

---

## Questão 1: receptor com teclado

O teclado não pode ser lido com `scanf` ou `getchar`: isso bloquearia a thread do `GMainLoop`, e o bus e os timers parariam. A solução registra o stdin como mais uma fonte de eventos do loop:

```c
GIOChannel *in = g_io_channel_unix_new(STDIN_FILENO);
app.in_id = g_io_add_watch(in, G_IO_IN | G_IO_HUP | G_IO_ERR, on_stdin, &app);
```

A callback lê a linha com `g_io_channel_read_line` e trata cada caractere. Por isso `++` (e Enter) sobe o volume duas vezes.

Pontos que costumam custar nota:

- `volume` é `gdouble` e `mute` é `gboolean`: no `g_object_set`, use `1.0`, não `1`.
- Leia o valor atual com `g_object_get` antes de somar; não guarde uma cópia que pode ficar desatualizada.
- Quando o stdin fecha (EOF), a callback devolve `G_SOURCE_REMOVE`; senão o loop a chama sem parar e a CPU vai a 100%.
- `MIN` e `MAX` vêm do GLib, não precisa escrever.

## Questão 2: áudio e vídeo juntos

No transmissor, uma única descrição de `gst_parse_launch` contém duas cadeias. Cada cadeia começa numa fonte, e as duas ficam no mesmo pipeline e no mesmo relógio:

```
audiotestsrc ... ! opusenc ! rtpopuspay pt=97 ! udpsink port=P
videotestsrc ... ! x264enc ... ! rtph264pay pt=96 config-interval=-1 ! udpsink port=P+2
```

No receptor, cada `udpsrc` tem as **caps do seu fluxo** e um `rtpjitterbuffer` próprio. Os dois jitter buffers têm nome (`name=jb_audio`, `name=jb_video`) e são recuperados com `gst_bin_get_by_name`, que devolve uma referência nova: dê `gst_object_unref` no fim.

Resposta da pergunta teórica:

- **Duas portas:** cada sessão RTP leva um único tipo de mídia, com a sua sequência, o seu SSRC e o seu relógio (48 kHz no áudio, 90 kHz no vídeo). Por convenção, a porta par carrega o RTP e a ímpar seguinte o RTCP. Por isso o vídeo vai em P+2, não em P+1.
- **Sincronia labial:** os timestamps de áudio e vídeo começam em valores aleatórios e usam relógios diferentes, então não dá para compará-los diretamente. O **RTCP Sender Report** associa o timestamp RTP de cada fluxo a um horário NTP comum. Com `rtpbin` nos dois lados, trocando RTCP, o receptor alinha os fluxos ([receitas §9](../../pratica/receitas.md#9-rtcp-com-rtpbin)).

## Questão 3: estatísticas sobre o vídeo

- O `textoverlay` fica **depois do decoder**, porque desenha sobre vídeo bruto (`video/x-raw`). Antes do decoder ele não negocia caps.
- A propriedade `text` pode mudar com o pipeline em PLAYING. Um timer de 1 s (`g_timeout_add_seconds`) monta a frase e chama `g_object_set(osd, "text", ...)`.
- **Pacotes por segundo:** `num-pushed` é cumulativo. Guarde o valor anterior e subtraia.
- **Perda em %:** `lost / (pushed + lost)`.
- **Jitter:** `avg-jitter` vem em nanossegundos; divida por 10⁶ para ter ms.
- **Quadros por segundo:** uma probe de buffer no pad `video_sink` do `textoverlay` conta os quadros. A probe roda na thread de streaming e o timer na thread principal, por isso o contador usa `g_atomic_int_*`.

Com 5% de perda simulada, o teste mostrou `perdidos: 41 (3.8%)`. A taxa medida fica abaixo dos 5% configurados: `num-lost` só conta as lacunas que o jitter buffer declara perdidas, e as perdas no fim de uma rajada podem nem chegar a ser notadas.

## Questão 4: transmissor com teclado

- Antes de mudar uma propriedade em PLAYING, confira com `gst-inspect-1.0 elemento`. No `x264enc`, `bitrate` aparece como *changeable in … PLAYING state*.
- Enums como `pattern`, `tune`, `speed-preset` e `leaky` são definidos pelo nome, com `gst_util_set_object_arg`. Assim não é preciso decorar números.
- Preto e branco: `videobalance saturation=0.0`. Colorido: `1.0`.
- Taxa medida: uma probe na saída do `rtph264pay` soma `gst_buffer_get_size` de cada pacote, e um timer a cada 2 s calcula `bytes × 8 / 2 s`.

Repare no resultado do teste: com 1200 kbit/s configurados, a taxa medida ficou em torno de 250–300 kbit/s com `smpte` e subiu para 420–520 kbit/s com `snow` (ruído, difícil de comprimir). **O `bitrate` do `x264enc` é um alvo, não uma taxa garantida**: a taxa real depende do conteúdo, e com essas configurações ficou abaixo do alvo. Isso é uma boa observação para escrever na prova.

## Questão 5: tocar e gravar

- **Onde fica o `tee`:** depois do `rtpopusdepay`, antes do `opusdec`. O ramo de gravação recebe o Opus ainda comprimido, e `opusparse ! oggmux ! filesink` só troca o contêiner. Se o `tee` ficasse depois do decoder, seria preciso recodificar, gastando CPU e perdendo qualidade.
- **`queue` em cada ramo do `tee`:** sem ela, os dois ramos rodam na mesma thread e um trava o outro.
- **Ordem das ligações:** de cima para baixo, a fonte até o `tee` e depois cada ramo. `gst_element_link_many(tee, q_rec, ...)` pede sozinho um pad `src_%u` do `tee`.
- **EOS:** o Ctrl+C e o timer não param o pipeline direto; eles mandam `gst_event_new_eos()`. O EOS percorre os dois ramos, o `oggmux` escreve as últimas páginas e só então chega a mensagem `GST_MESSAGE_EOS` no bus. Aí o arquivo está completo. Um segundo Ctrl+C sai sem esperar.

O teste gravou 4 s e o `gst-discoverer-1.0` leu o arquivo como `Opus`, com duração de 3,9 s.

---

## Como testar

O script roda cada solução contra os exemplos da pasta `pratica` e confere a saída. Compile as duas pastas e depois rode o script a partir da raiz do repositório:

```bash
cmake -S pratica -B pratica/build && cmake --build pratica/build -j
```

```bash
cmake -S simulado -B simulado/build && cmake --build simulado/build -j
```

```bash
simulado/testar-simulado.sh simulado/build pratica/build
```

Em 2026-12-02, num container Fedora 44 com GStreamer 1.28.9, os 8 testes passaram: as cinco questões, mais a perda simulada da Q3 e a recepção da Q4 no `07`. A verificação foi feita por logs e pelo `gst-discoverer`; o áudio não foi ouvido e o vídeo não foi visto.

Para usar à mão, em dois terminais (exemplo da Q1):

```bash
./simulado/build/q1_rx_audio_teclado 5000 200
```

```bash
./pratica/build/04_audio_rtp_tx 127.0.0.1 5000 test l16
```
