# 5. Estrutura e funcionamento de pipelines multimídia (GStreamer)

[← Voltar ao índice](../README.md)

## 5.1 O modelo de pipeline

Um **pipeline multimídia** é uma cadeia de etapas de processamento por onde os dados fluem, de uma **fonte** até um **destino**. Cada etapa faz uma coisa (ler, converter, codificar, transmitir…) e repassa o resultado.

```
 FONTE (source)  ──►  FILTROS / CONVERSORES / CODECS  ──►  DESTINO (sink)
  produz dados          transformam dados                  consome dados
  videotestsrc          videoconvert, x264enc              autovideosink, udpsink
```

Vantagens: **modularidade** (troca uma peça sem mexer nas outras), **reuso**, **paralelismo** (threads por ramo), **negociação automática de formatos**.

## 5.2 Conceitos do GStreamer

| Conceito | O que é |
|---|---|
| **Elemento** (`GstElement`) | Bloco de processamento. Tipos: **source** (só produz), **filter/converter/codec** (entra e sai), **sink** (só consome), **demuxer** (1 entrada → N saídas), **muxer** (N → 1). |
| **Pad** (`GstPad`) | "Porta" do elemento. **src pad** = saída; **sink pad** = entrada. Liga-se src → sink. |
| **Disponibilidade do pad** | **Always** (sempre existe), **Sometimes** (aparece em tempo de execução, ex.: `tsdemux`, `uridecodebin` → sinal **`pad-added`**), **Request** (criado sob pedido, ex.: `tee` `src_%u`, `mpegtsmux` `sink_%d`). |
| **Caps** (*capabilities*) | Descrição do formato dos dados que passam por um pad: tipo MIME + campos. Ex.: `video/x-raw,format=I420,width=640,height=480,framerate=30/1`. |
| **Negociação de caps** | Elementos vizinhos combinam um formato comum. `capsfilter` (ou `!caps!` no gst-launch) **força** um formato. |
| **Bin** (`GstBin`) | Contêiner de elementos tratado como um elemento só. |
| **Pipeline** (`GstPipeline`) | Bin de nível superior: tem **relógio (clock)** e **bus**. |
| **Bus** (`GstBus`) | Canal de **mensagens** dos elementos para a aplicação: `ERROR`, `WARNING`, `EOS`, `STATE_CHANGED`, `ELEMENT` (ex.: `drop-msg`, `GstUDPSrcTimeout`)… |
| **Buffer** (`GstBuffer`) | Unidade de dados (um pedaço de áudio, um quadro, um pacote) com **timestamps** (PTS/DTS) e duração. |
| **Evento** (`GstEvent`) | Controle que viaja junto dos dados: `EOS`, `SEGMENT`, `FLUSH`, `SEEK`, eventos customizados (ex.: `GstRTPPacketLost`). |
| **Query** | Pergunta a um elemento/pipeline: posição, duração, **latência**. |
| **Probe** | Callback "grudado" num pad para observar/alterar buffers e eventos (medir bitrate, detectar 1º pacote, contar perdas). |
| **Propriedades** | Configuração dos elementos (`g_object_set(e, "port", 5000, NULL)`). Ver com `gst-inspect-1.0 <elemento>`. |
| **Sinais** | Notificações do elemento (`pad-added`, `no-more-pads`) → `g_signal_connect`. |
| **Plugin** | Biblioteca que fornece elementos (`base`, `good`, `bad`, `ugly`, `libav`). |

## 5.3 Estados

```
NULL ⇄ READY ⇄ PAUSED ⇄ PLAYING
```

| Estado | Significado |
|---|---|
| **NULL** | Estado inicial; nenhum recurso alocado. **Volte a NULL antes de liberar** (`gst_object_unref`). |
| **READY** | Recursos globais alocados (abre dispositivos/sockets), nenhum dado fluindo. |
| **PAUSED** | Dados fluem até o sink e param: **preroll** (o sink segura o 1º buffer — ex.: mostra o 1º quadro). Relógio parado. |
| **PLAYING** | Relógio correndo, dados fluindo e sendo apresentados. |

- Mudanças podem ser **assíncronas** (`GST_STATE_CHANGE_ASYNC`) — o pipeline termina de mudar quando o preroll acontece.
- **Fontes ao vivo** (`is-live=TRUE`, `udpsrc`, câmera, microfone) não fazem preroll em PAUSED (`GST_STATE_CHANGE_NO_PREROLL`) e só produzem dados em PLAYING.
- Falha ao ir para PLAYING (`GST_STATE_CHANGE_FAILURE`) → a causa real está numa mensagem `ERROR` no bus (ex.: porta UDP em uso).

## 5.4 Fluxo de dados, tempo e threads

- Os dados fluem **downstream** (fonte → sink) em modo *push* (o mais comum). Eventos podem ir **downstream** (EOS, segment) ou **upstream** (seek, QoS).
- **Relógio e sincronização:** o pipeline escolhe um *clock*; cada buffer tem **PTS** (instante de apresentação). O sink espera até `running_time = PTS` para apresentar (`sync=true`). Com `sync=false`, apresenta imediatamente.
- **Latência:** o pipeline consulta a latência de cada elemento (query LATENCY) e ajusta os sinks para que fontes ao vivo não cheguem "atrasadas".
- **Threads:** cada fonte roda em sua própria *streaming thread*. Um elemento **`queue`** cria uma **nova thread** a partir dele → use `queue` em **cada ramo** depois de um `tee` ou demuxer, e para desacoplar rede de reprodução. Callbacks de probe rodam nas streaming threads; o bus watch e timers rodam na thread principal (GMainLoop).
- **EOS:** fim do fluxo. Para fechar corretamente um arquivo gravado (MP4/MKV), envie `gst_element_send_event(pipeline, gst_event_new_eos())` e espere a mensagem EOS no bus antes de ir a NULL.

## 5.5 Linha de comando

### `gst-launch-1.0` (montar pipelines rapidamente)

```bash
# sintaxe: elemento propriedade=valor ! elemento ! caps ! elemento
gst-launch-1.0 videotestsrc pattern=ball ! videoconvert ! autovideosink

# forçar caps (640x480, 30 fps)
gst-launch-1.0 videotestsrc ! video/x-raw,width=640,height=480,framerate=30/1 ! videoconvert ! autovideosink

# ramos com tee (cada ramo com queue); "t." referencia o elemento nomeado
gst-launch-1.0 videotestsrc ! tee name=t \
  t. ! queue ! videoconvert ! autovideosink \
  t. ! queue ! videoconvert ! x264enc tune=zerolatency ! mp4mux ! filesink location=saida.mp4 -e

# -e : ao apertar Ctrl+C envia EOS (necessário para MP4 ficar válido)
# -v : mostra os caps negociados (útil para copiar os caps RTP para o receptor)
```

### Pipelines da disciplina em uma linha

```bash
# ÁUDIO L16 RTP/UDP (equivalente ao transmissor.c / receptor.c)
gst-launch-1.0 -v audiotestsrc is-live=true freq=440 ! audioconvert ! audioresample \
  ! audio/x-raw,format=S16BE,rate=44100,channels=2 ! rtpL16pay pt=96 ! udpsink host=127.0.0.1 port=5000

gst-launch-1.0 udpsrc port=5000 \
  caps="application/x-rtp,media=audio,clock-rate=44100,encoding-name=L16,encoding-params=2,channels=2,payload=96" \
  ! rtpjitterbuffer latency=200 ! rtpL16depay ! queue ! audioconvert ! audioresample ! autoaudiosink

# VÍDEO H.264 em MPEG-TS/UDP (Parte 2 — servidor/cliente)
gst-launch-1.0 videotestsrc is-live=true pattern=ball ! videoconvert ! videoscale ! videorate \
  ! video/x-raw,format=I420,width=640,height=360,framerate=25/1 \
  ! queue max-size-buffers=3 leaky=downstream \
  ! x264enc tune=zerolatency speed-preset=ultrafast bitrate=500 key-int-max=25 \
  ! h264parse config-interval=-1 ! mpegtsmux alignment=7 ! udpsink host=127.0.0.1 port=5000 sync=false

gst-launch-1.0 udpsrc port=5000 caps="video/mpegts,systemstream=true,packetsize=188" \
  ! queue ! tsdemux ! queue ! h264parse ! avdec_h264 ! videoconvert ! autovideosink sync=false

# Teste rápido do receptor com VLC (Parte 1): vlc udp://@:5000
```

### `gst-inspect-1.0` (descobrir elementos e propriedades)

```bash
gst-inspect-1.0                    # lista todos os elementos
gst-inspect-1.0 rtpjitterbuffer    # pads, caps, propriedades, sinais
gst-inspect-1.0 | grep -i h264     # procurar elementos
```

Na saída, procure: **Pad Templates** (nomes, direção, disponibilidade, caps), **Element Properties** (nome, tipo, faixa, padrão), **Element Signals**.

### Depuração

```bash
GST_DEBUG=3 ./receptor                  # avisos e erros de todos os elementos
GST_DEBUG=rtpjitterbuffer:6 ./receptor  # detalhado só de um elemento
GST_DEBUG_DUMP_DOT_DIR=/tmp ./app       # gera .dot do pipeline (no código: GST_DEBUG_BIN_TO_DOT_FILE)
dot -Tpng /tmp/arquivo.dot -o pipeline.png
```

## 5.6 Esqueleto de uma aplicação em C (padrão usado nas aulas)

```c
#include <gst/gst.h>

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  GMainLoop *loop = data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err; gchar *dbg;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(loop);
      break;
    }
    case GST_MESSAGE_EOS: g_main_loop_quit(loop); break;
    default: break;
  }
  return TRUE;                                     /* mantém o watch */
}

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);                          /* 1. inicializa */

  GstElement *pipeline = gst_pipeline_new("p");    /* 2. cria elementos */
  GstElement *src  = gst_element_factory_make("videotestsrc", "src");
  GstElement *conv = gst_element_factory_make("videoconvert", "conv");
  GstElement *sink = gst_element_factory_make("autovideosink", "sink");
  if (!pipeline || !src || !conv || !sink) { g_printerr("elemento ausente\n"); return 1; }

  g_object_set(src, "pattern", 18, NULL);          /* 3. propriedades (18 = ball) */

  gst_bin_add_many(GST_BIN(pipeline), src, conv, sink, NULL);   /* 4. adiciona ao bin */
  if (!gst_element_link_many(src, conv, sink, NULL)) return 1;  /* 5. liga */

  GMainLoop *loop = g_main_loop_new(NULL, FALSE);  /* 6. bus + loop */
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, loop);

  gst_element_set_state(pipeline, GST_STATE_PLAYING);  /* 7. toca */
  g_main_loop_run(loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);     /* 8. libera */
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(loop);
  return 0;
}
```

Atalho: `gst_parse_launch("videotestsrc ! videoconvert ! autovideosink", &err)` cria o pipeline a partir da mesma sintaxe do `gst-launch-1.0`; depois `gst_bin_get_by_name()` recupera elementos nomeados (`name=...`) para configurar.

Referência completa da API usada nas aulas: [`pratica/referencia-api.md`](../pratica/referencia-api.md).

## 5.7 Resumo

- Pipeline = **source → filtros → sink**, ligados por **pads** com **caps** negociados.
- Pads **always / sometimes (`pad-added`) / request (`tee`)**.
- Estados **NULL → READY → PAUSED (preroll) → PLAYING**; fontes ao vivo não fazem preroll.
- **Bus** leva mensagens à aplicação; **probes** observam dados nos pads; **queue** cria threads.
- Ferramentas: `gst-launch-1.0` (testar), `gst-inspect-1.0` (descobrir), `GST_DEBUG` (depurar).
