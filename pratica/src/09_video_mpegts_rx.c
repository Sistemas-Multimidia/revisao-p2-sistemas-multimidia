/*
 * 09_video_mpegts_rx.c — Receptor da Parte 2 da aula: MPEG-TS/UDP -> tsdemux -> H.264 -> tela
 *
 *   udpsrc(caps video/mpegts, buffer-size 2 MB) -> queue -> tsdemux ~~(pad-added)~~>
 *     queue -> h264parse -> avdec_h264|openh264dec -> videoconvert -> autovideosink
 *
 * tsdemux cria os pads de saída só depois de ler a PAT/PMT do fluxo: pads "sometimes".
 * Por isso a segunda metade é ligada no callback pad-added (mesmo padrão do 03).
 *
 * Uso: ./09_video_mpegts_rx [porta=5000] [gravar.ts]
 *   Se um segundo argumento for passado, o TS recebido também é salvo em arquivo (tee).
 */
#include <gst/gst.h>
#include <stdlib.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

typedef struct {
  GstElement *video_queue;   /* primeiro elemento do ramo de vídeo após o demux */
  GMainLoop  *loop;
} App;

static void on_pad_added(GstElement *demux, GstPad *pad, App *app) {
  gchar *name = gst_pad_get_name(pad);
  GstCaps *caps = gst_pad_get_current_caps(pad);
  if (!caps) caps = gst_pad_query_caps(pad, NULL);
  const gchar *type = gst_structure_get_name(gst_caps_get_structure(caps, 0));
  g_print("[RX] tsdemux criou o pad %s (%s)\n", name, type);

  if (g_str_has_prefix(type, "video/x-h264")) {
    GstPad *sink = gst_element_get_static_pad(app->video_queue, "sink");
    if (!gst_pad_is_linked(sink) && GST_PAD_LINK_FAILED(gst_pad_link(pad, sink)))
      g_printerr("[RX] Falha ao ligar o vídeo.\n");
    gst_object_unref(sink);
  }
  gst_caps_unref(caps);
  g_free(name);
}

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer user_data) {
  App *app = user_data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[RX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(app->loop);
      break;
    }
    case GST_MESSAGE_EOS:
      g_main_loop_quit(app->loop);
      break;
    case GST_MESSAGE_ELEMENT: {
      const GstStructure *s = gst_message_get_structure(msg);
      if (s && gst_structure_has_name(s, "GstUDPSrcTimeout"))
        g_print("[RX] Nenhum pacote há 3 s\n");
      break;
    }
    default: break;
  }
  return TRUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer user_data) {
  g_main_loop_quit(((App *) user_data)->loop);
  return G_SOURCE_REMOVE;
}
#endif

int main(int argc, char *argv[]) {
  App app = {0};
  gst_init(&argc, &argv);

  gint port            = argc > 1 ? atoi(argv[1]) : 5000;
  const gchar *arquivo = argc > 2 ? argv[2] : NULL;

  GstElement *pipeline = gst_pipeline_new("mpegts-rx");
  GstElement *src      = gst_element_factory_make("udpsrc",       "rede");
  GstElement *q_in     = gst_element_factory_make("queue",        "fila_rede");
  GstElement *demux    = gst_element_factory_make("tsdemux",      "demux");
  app.video_queue      = gst_element_factory_make("queue",        "fila_video");
  GstElement *parse    = gst_element_factory_make("h264parse",    "parse");
  GstElement *dec      = gst_element_factory_make("avdec_h264",   "decoder");
  if (!dec) dec        = gst_element_factory_make("openh264dec",  "decoder");
  GstElement *conv     = gst_element_factory_make("videoconvert", "conv");
  GstElement *sink     = gst_element_factory_make("autovideosink","tela");
  if (!pipeline || !src || !q_in || !demux || !app.video_queue || !parse || !dec || !conv || !sink) {
    g_printerr("[RX] Elemento ausente.\n");
    return EXIT_FAILURE;
  }

  GstCaps *caps = gst_caps_from_string("video/mpegts,systemstream=(boolean)true,packetsize=(int)188");
  g_object_set(src, "port", port, "caps", caps,
                    "buffer-size", 2 * 1024 * 1024,                 /* buffer do socket: absorve rajadas */
                    "timeout", (guint64) 3 * GST_SECOND, NULL);
  gst_caps_unref(caps);
  g_object_set(sink, "sync", FALSE, NULL);                         /* exibe assim que decodifica */

  gst_bin_add_many(GST_BIN(pipeline), src, q_in, demux, app.video_queue, parse, dec, conv, sink, NULL);

  /* Ramo opcional de gravação: udpsrc -> tee -> (queue -> demux) + (queue -> filesink) */
  if (arquivo) {
    GstElement *tee   = gst_element_factory_make("tee",      "tee");
    GstElement *q_rec = gst_element_factory_make("queue",    "fila_gravacao");
    GstElement *fsink = gst_element_factory_make("filesink", "arquivo");
    g_object_set(fsink, "location", arquivo, NULL);
    gst_bin_add_many(GST_BIN(pipeline), tee, q_rec, fsink, NULL);
    if (!gst_element_link_many(src, tee, q_in, demux, NULL) ||
        !gst_element_link_many(tee, q_rec, fsink, NULL)) {
      g_printerr("[RX] Falha ao ligar o tee.\n");
      return EXIT_FAILURE;
    }
    g_print("[RX] Gravando o TS recebido em %s (MPEG-TS pode ser cortado sem finalizar)\n", arquivo);
  } else if (!gst_element_link_many(src, q_in, demux, NULL)) {
    g_printerr("[RX] Falha ao ligar a entrada.\n");
    return EXIT_FAILURE;
  }

  if (!gst_element_link_many(app.video_queue, parse, dec, conv, sink, NULL)) {
    g_printerr("[RX] Falha ao ligar o ramo de vídeo.\n");
    return EXIT_FAILURE;
  }
  g_signal_connect(demux, "pad-added", G_CALLBACK(on_pad_added), &app);

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, &app);
#endif

  g_print("[RX] Escutando MPEG-TS na porta %d\n", port);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
