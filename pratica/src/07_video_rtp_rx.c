/*
 * 07_video_rtp_rx.c — Receptor de vídeo H.264 sobre RTP/UDP com jitter buffer e métricas
 *
 *   udpsrc(caps RTP) -> rtpjitterbuffer -> rtph264depay -> h264parse -> decoder
 *                    -> videoconvert -> fpsdisplaysink(autovideosink)
 *
 * Mostra: caps obrigatórias no udpsrc, jitter buffer (latência x perdas), escolha de
 *         decodificador com fallback, estatísticas do jitter buffer e FPS renderizado.
 *
 * Uso: ./07_video_rtp_rx [porta=5004] [latencia_ms=200] [mostrar_fps=1]
 */
#include <gst/gst.h>
#include <stdlib.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

typedef struct {
  GstElement *pipeline;
  GstElement *jitter;
  GMainLoop  *loop;
  guint64     frames;   /* quadros que chegaram ao decodificador */
} App;

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer user_data) {
  App *app = user_data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[RX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      if (dbg) g_printerr("[RX] Debug: %s\n", dbg);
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
        g_print("[RX] Nenhum pacote há 3 s (transmissor ligado? porta certa?)\n");
      else if (s && gst_structure_has_name(s, "drop-msg")) {
        guint seq = 0;
        gst_structure_get_uint(s, "seqnum", &seq);
        g_print("[DROP] pacote seq=%u descartado (chegou tarde)\n", seq);
      }
      break;
    }
    default: break;
  }
  return TRUE;
}

/* Probe no sink do decoder: conta quadros H.264 (access units) */
static GstPadProbeReturn frame_probe(GstPad *pad, GstPadProbeInfo *info, gpointer user_data) {
  ((App *) user_data)->frames++;
  return GST_PAD_PROBE_OK;
}

static gboolean print_stats(gpointer user_data) {
  App *app = user_data;
  static guint64 last_frames = 0;
  GstStructure *st = NULL;
  g_object_get(app->jitter, "stats", &st, NULL);
  guint64 pushed = 0, lost = 0, late = 0;
  if (st) {
    gst_structure_get_uint64(st, "num-pushed", &pushed);
    gst_structure_get_uint64(st, "num-lost", &lost);
    gst_structure_get_uint64(st, "num-late", &late);
    gst_structure_free(st);
  }
  gdouble perda = (pushed + lost) ? 100.0 * lost / (pushed + lost) : 0.0;
  g_print("[STATS] fps~%.1f  pushed=%" G_GUINT64_FORMAT " lost=%" G_GUINT64_FORMAT
          " late=%" G_GUINT64_FORMAT " perda=%.1f%%\n",
          (app->frames - last_frames) / 2.0, pushed, lost, late, perda);
  last_frames = app->frames;
  return G_SOURCE_CONTINUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer user_data) {
  g_print("\n[RX] Ctrl+C\n");
  g_main_loop_quit(((App *) user_data)->loop);
  return G_SOURCE_REMOVE;
}
#endif

int main(int argc, char *argv[]) {
  App app = {0};
  gst_init(&argc, &argv);

  gint port     = argc > 1 ? atoi(argv[1]) : 5004;
  guint latency = argc > 2 ? (guint) atoi(argv[2]) : 200;
  gboolean fps  = argc > 3 ? atoi(argv[3]) != 0 : TRUE;

  app.pipeline        = gst_pipeline_new("video-rtp-rx");
  GstElement *src     = gst_element_factory_make("udpsrc",          "rede");
  app.jitter          = gst_element_factory_make("rtpjitterbuffer", "jitter");
  GstElement *depay   = gst_element_factory_make("rtph264depay",    "depay");
  GstElement *parse   = gst_element_factory_make("h264parse",       "parse");
  GstElement *dec     = gst_element_factory_make("avdec_h264",      "decoder");
  if (!dec) dec       = gst_element_factory_make("openh264dec",     "decoder");
  GstElement *conv    = gst_element_factory_make("videoconvert",    "conv");
  GstElement *sink    = fps ? gst_element_factory_make("fpsdisplaysink", "tela") : NULL;
  if (!sink) sink     = gst_element_factory_make("autovideosink",   "tela");

  if (!app.pipeline || !src || !app.jitter || !depay || !parse || !dec || !conv || !sink) {
    g_printerr("[RX] Elemento ausente (avdec_h264/openh264dec? gst-plugins-good/bad?).\n");
    return EXIT_FAILURE;
  }

  /* Sem caps o rtph264depay não sabe o que chega: UDP não carrega essa informação (seria SDP) */
  GstCaps *caps = gst_caps_from_string(
      "application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96");
  g_object_set(src, "port", port, "caps", caps,
                    "timeout", (guint64) 3 * GST_SECOND, NULL);
  gst_caps_unref(caps);

  g_object_set(app.jitter, "latency", latency,
                           "do-lost", TRUE,
                           "post-drop-messages", TRUE, NULL);
  g_object_set(sink, "sync", TRUE, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), src, app.jitter, depay, parse, dec, conv, sink, NULL);
  if (!gst_element_link_many(src, app.jitter, depay, parse, dec, conv, sink, NULL)) {
    g_printerr("[RX] Falha ao ligar os elementos.\n");
    return EXIT_FAILURE;
  }

  GstPad *dec_sink = gst_element_get_static_pad(dec, "sink");
  gst_pad_add_probe(dec_sink, GST_PAD_PROBE_TYPE_BUFFER, frame_probe, &app, NULL);
  gst_object_unref(dec_sink);

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_timeout_add_seconds(2, print_stats, &app);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, &app);
#endif

  g_print("[RX] Escutando RTP H.264 na porta %d  jitterbuffer=%u ms  decoder=%s\n",
          port, latency, GST_OBJECT_NAME(gst_element_get_factory(dec)));
  gst_element_set_state(app.pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  print_stats(&app);
  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
