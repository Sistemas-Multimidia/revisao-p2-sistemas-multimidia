# Referência rápida da API C do GStreamer

[← Voltar à prática](README.md)

Agrupada pela ordem em que aparece num programa. O exemplo de cada chamada está entre parênteses.

## Esqueleto mínimo

```c
#include <gst/gst.h>

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);                                       /* 1. inicializa */

  GstElement *pipeline = gst_pipeline_new("p");                 /* 2. cria */
  GstElement *src  = gst_element_factory_make("videotestsrc", "src");
  GstElement *conv = gst_element_factory_make("videoconvert", "conv");
  GstElement *sink = gst_element_factory_make("autovideosink", "sink");
  if (!pipeline || !src || !conv || !sink) { g_printerr("elemento ausente\n"); return 1; }

  g_object_set(src, "is-live", TRUE, NULL);                     /* 3. configura */

  gst_bin_add_many(GST_BIN(pipeline), src, conv, sink, NULL);   /* 4. adiciona e liga */
  if (!gst_element_link_many(src, conv, sink, NULL)) { g_printerr("link falhou\n"); return 1; }

  GMainLoop *loop = g_main_loop_new(NULL, FALSE);               /* 5. bus + loop */
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, loop);                       /* bus_call: ERROR/EOS -> g_main_loop_quit */

  gst_element_set_state(pipeline, GST_STATE_PLAYING);           /* 6. roda */
  g_main_loop_run(loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);              /* 7. libera */
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);                                   /* libera os elementos junto */
  g_main_loop_unref(loop);
  return 0;
}
```

Para compilar fora do CMake:

```bash
gcc prog.c -o prog $(pkg-config --cflags --libs gstreamer-1.0)
```

## Criar e montar

| Chamada | Para quê |
|---|---|
| `gst_parse_launch("a ! b ! c", &err)` | Pipeline inteiro a partir de texto (01) |
| `gst_pipeline_new(nome)` | Pipeline vazio (tem relógio e bus) |
| `gst_element_factory_make(fabrica, nome)` | Cria elemento; devolve `NULL` se o plugin não existe |
| `gst_bin_add_many(GST_BIN(p), a, b, ..., NULL)` | Coloca elementos no pipeline (o pipeline passa a ser dono deles) |
| `gst_element_link_many(a, b, c, ..., NULL)` | Liga em sequência; `FALSE` se as caps não combinam |
| `gst_element_link_filtered(a, b, caps)` | Liga com um capsfilter implícito |
| `gst_element_link_pads(a, "src", b, "video_%u")` | Liga pads escolhidos (inclusive request pad por template) (10) |
| `gst_bin_get_by_name(GST_BIN(p), "nome")` | Acha elemento pelo nome; dar `gst_object_unref` depois (01) |

## Propriedades e caps

| Chamada | Para quê |
|---|---|
| `g_object_set(el, "prop", valor, ..., NULL)` | Define propriedades. **O tipo do valor tem que bater**: `gint`, `guint`, `guint64` com cast (`(guint64) 3 * GST_SECOND`), `gfloat` com sufixo `f`, `gdouble`, `gboolean`, string |
| `g_object_get(el, "prop", &var, ..., NULL)` | Lê (strings e structures lidas devem ser liberadas) |
| `gst_util_set_object_arg(G_OBJECT(el), "prop", "texto")` | Define pelo texto, útil para **enums** (`"ball"`, `"zerolatency"`, `"downstream"`) (02) |
| `gst_caps_from_string("video/x-raw,width=640")` | Caps a partir de texto |
| `gst_caps_new_simple("video/x-raw", "width", G_TYPE_INT, 640, "framerate", GST_TYPE_FRACTION, 25, 1, NULL)` | Caps campo a campo |
| `gst_caps_unref(caps)` | Depois de passar as caps ao `g_object_set` |
| `gst_pad_get_current_caps(pad)` / `gst_pad_query_caps(pad, NULL)` | Caps de um pad |
| `gst_structure_get_name(gst_caps_get_structure(caps, 0))` | Tipo de mídia: `"video/x-raw"`, `"audio/x-raw"`, `"video/x-h264"` (03) |

## Pads dinâmicos e request pads

```c
/* pads "sometimes" (decodebin, uridecodebin, tsdemux, rtpbin): ligar quando aparecem */
g_signal_connect(demux, "pad-added", G_CALLBACK(on_pad_added), dados);

static void on_pad_added(GstElement *el, GstPad *novo, gpointer dados) {
  GstPad *destino = gst_element_get_static_pad(fila, "sink");
  if (!gst_pad_is_linked(destino)) gst_pad_link(novo, destino);   /* GST_PAD_LINK_OK = 0 */
  gst_object_unref(destino);
}

/* pads "request" (tee, muxers, compositor, audiomixer): pedir e devolver */
GstPad *p = gst_element_request_pad_simple(tee, "src_%u");         /* < 1.20: gst_element_get_request_pad */
gst_pad_link(p, gst_element_get_static_pad(fila, "sink"));
/* ... no fim: */
gst_element_release_request_pad(tee, p);
gst_object_unref(p);
```

## Estados

| Chamada | Observação |
|---|---|
| `gst_element_set_state(p, GST_STATE_PLAYING)` | Retorna `GST_STATE_CHANGE_FAILURE`, `SUCCESS`, `ASYNC` ou `NO_PREROLL` (fonte ao vivo) |
| `gst_element_get_state(p, &atual, &pendente, GST_CLOCK_TIME_NONE)` | Espera a mudança assíncrona terminar |
| `GST_STATE_NULL → READY → PAUSED → PLAYING` | READY abre recursos (socket, dispositivo). PAUSED faz o preroll (1º buffer). PLAYING faz o relógio correr |
| `gst_element_state_get_name(estado)` | Texto, para log |

## Bus e mensagens

```c
static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err; gchar *dbg;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("Erro de %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_error_free(err); g_free(dbg);
      g_main_loop_quit(data);
      break;
    }
    case GST_MESSAGE_EOS:           g_main_loop_quit(data); break;
    case GST_MESSAGE_STATE_CHANGED: /* gst_message_parse_state_changed(msg, &old, &new, NULL) */ break;
    case GST_MESSAGE_ELEMENT:       /* gst_message_get_structure(msg): "GstUDPSrcTimeout", "drop-msg"... */ break;
    default: break;
  }
  return TRUE;                      /* TRUE = continua recebendo */
}
```

Sem `GMainLoop` (01): `gst_bus_timed_pop_filtered(bus, GST_CLOCK_TIME_NONE, GST_MESSAGE_ERROR | GST_MESSAGE_EOS)` bloqueia até chegar uma das mensagens.

## Eventos, consultas e seek

| Chamada | Para quê |
|---|---|
| `gst_element_send_event(p, gst_event_new_eos())` | Finalizar gravação corretamente (10) |
| `gst_element_query_position(p, GST_FORMAT_TIME, &pos)` | Posição em ns (02, 03) |
| `gst_element_query_duration(p, GST_FORMAT_TIME, &dur)` | Duração (arquivos) |
| `gst_element_seek_simple(p, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH \| GST_SEEK_FLAG_KEY_UNIT, pos)` | Pular para `pos` (03) |
| `gst_query_new_latency()` + `gst_element_query(p, q)` + `gst_query_parse_latency(q, &live, &min, &max)` | Latência total do pipeline (05) |
| `GST_TIME_FORMAT` / `GST_TIME_ARGS(t)` | Imprimir tempo como `0:00:01.234` |
| `GST_SECOND`, `GST_MSECOND` | Constantes de tempo (ns) |

## Probes

```c
gulong id = gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, cb, dados, NULL);
/* tipos: GST_PAD_PROBE_TYPE_BUFFER, _EVENT_DOWNSTREAM, _BLOCK_DOWNSTREAM ... */
/* retorno do cb: GST_PAD_PROBE_OK, _DROP, _REMOVE, _PASS */
gst_pad_remove_probe(pad, id);
```

- Buffer: `GST_PAD_PROBE_INFO_BUFFER(info)`, `gst_buffer_get_size(buf)`, `GST_BUFFER_PTS(buf)`.
- Evento: `GST_PAD_PROBE_INFO_EVENT(info)`, `GST_EVENT_TYPE(ev)`, `gst_event_get_structure(ev)`. Perda RTP: `gst_structure_has_name(s, "GstRTPPacketLost")` (05).

## Main loop do GLib

| Chamada | Para quê |
|---|---|
| `g_timeout_add(ms, cb, dados)` / `g_timeout_add_seconds(s, cb, dados)` | Timer; `cb` retorna `G_SOURCE_CONTINUE` ou `G_SOURCE_REMOVE` |
| `g_unix_signal_add(SIGINT, cb, dados)` | Tratar Ctrl+C dentro do loop (`#include <glib-unix.h>`) |
| `g_io_add_watch(g_io_channel_unix_new(STDIN_FILENO), G_IO_IN, cb, dados)` | Ler teclado sem bloquear ([receitas §5](receitas.md#5-mudar-propriedades-em-tempo-de-execução)) |
| `g_source_remove(id)` | Cancelar timer ou watch |

## Elementos mais usados (propriedades-chave)

| Elemento | Propriedades |
|---|---|
| `udpsink` | `host`, `port`, `sync=FALSE`, `async=FALSE`, `auto-multicast`, `ttl-mc` |
| `udpsrc` | `port`, `caps` (**obrigatório para RTP**), `address`, `buffer-size`, `timeout` (ns) |
| `rtpjitterbuffer` | `latency` (ms), `do-lost`, `post-drop-messages`, `drop-on-latency`, `stats` (leitura) |
| `x264enc` | `bitrate` (kbit/s), `tune=zerolatency`, `speed-preset=ultrafast`, `key-int-max` |
| `rtph264pay` / `h264parse` | `config-interval=-1` (SPS/PPS a cada IDR); `pt` no payloader |
| `mpegtsmux` | `alignment=7` (7 × 188 B por datagrama) |
| `opusenc` / `opusdec` | `bitrate` (bit/s) / `plc=TRUE` (esconde perdas) |
| `queue` | `max-size-buffers`, `max-size-bytes`, `max-size-time`, `leaky=downstream` |
| `volume` | `volume` (0–10), `mute` |
| `videobalance` | `brightness`, `contrast`, `saturation`, `hue` |
| `videotestsrc` / `audiotestsrc` | `pattern` / `wave`, `freq`; `is-live`, `num-buffers` |
| `filesink` | `location` |
| `gtk4paintablesink` | `paintable` (leitura) → `gtk_picture_set_paintable` (11) |

Para conferir qualquer propriedade: `gst-inspect-1.0 elemento`. Os *flags* dizem se ela muda em PLAYING.
