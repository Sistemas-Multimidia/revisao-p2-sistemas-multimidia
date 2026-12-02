/*
 * q3_rx_video_osd.c — Solução da Questão 3
 *
 * Receptor H.264/RTP (par do 06_video_rtp_tx) que escreve as estatísticas sobre o vídeo.
 *
 *   udpsrc -> rtpjitterbuffer(jb) -> rtph264depay -> h264parse -> decoder -> videoconvert
 *          -> textoverlay(osd) -> videoconvert -> autovideosink
 *
 * - pacotes/s e jitter: propriedade "stats" do rtpjitterbuffer (diferença a cada 1 s);
 * - fps exibidos: probe de buffer na entrada do textoverlay contando quadros;
 * - o texto vai para a propriedade "text" do textoverlay (pode mudar em PLAYING).
 *
 * Uso: ./q3_rx_video_osd [porta=5004] [latencia_ms=200]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <glib-unix.h>

typedef struct {
  GstElement *jb, *osd;
  GMainLoop  *loop;
  guint64     pushed_ant;   /* valor do último segundo, para calcular a taxa */
  gint        quadros;      /* contados pela probe; descontados a cada segundo */
} App;

static GstPadProbeReturn conta_quadro(GstPad *pad, GstPadProbeInfo *info, gpointer data) {
  g_atomic_int_inc(&((App *) data)->quadros);   /* a probe roda na thread de streaming */
  return GST_PAD_PROBE_OK;
}

static gboolean atualiza_osd(gpointer data) {
  App *app = data;
  GstStructure *st = NULL;
  g_object_get(app->jb, "stats", &st, NULL);
  if (!st) return G_SOURCE_CONTINUE;
  guint64 pushed = 0, lost = 0, jitter_ns = 0;
  gst_structure_get_uint64(st, "num-pushed", &pushed);
  gst_structure_get_uint64(st, "num-lost", &lost);
  gst_structure_get_uint64(st, "avg-jitter", &jitter_ns);
  gst_structure_free(st);

  guint64 pps  = pushed - app->pushed_ant;
  app->pushed_ant = pushed;
  gint    fps  = g_atomic_int_get(&app->quadros);
  g_atomic_int_add(&app->quadros, -fps);   /* desconta o que foi lido, sem perder quadros novos */
  double  perc = pushed + lost ? 100.0 * lost / (pushed + lost) : 0.0;

  gchar *txt = g_strdup_printf("RTP: %" G_GUINT64_FORMAT " pkt/s | perdidos: %" G_GUINT64_FORMAT
                               " (%.1f%%) | jitter: %.2f ms | fps: %d",
                               pps, lost, perc, jitter_ns / 1e6, fps);
  g_object_set(app->osd, "text", txt, NULL);
  g_print("[OSD] %s\n", txt);
  g_free(txt);
  return G_SOURCE_CONTINUE;
}

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  App *app = data;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *err = NULL; gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    g_printerr("[RX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
    g_clear_error(&err); g_free(dbg);
    g_main_loop_quit(app->loop);
  } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
    g_main_loop_quit(app->loop);
  }
  return TRUE;
}

static gboolean on_sigint(gpointer data) { g_main_loop_quit(((App *) data)->loop); return G_SOURCE_REMOVE; }

int main(int argc, char *argv[]) {
  App app = {0};
  gint porta    = argc > 1 ? atoi(argv[1]) : 5004;
  gint latencia = argc > 2 ? atoi(argv[2]) : 200;
  gst_init(&argc, &argv);

  GstElementFactory *f = gst_element_factory_find("avdec_h264");
  const gchar *dec = f ? "avdec_h264" : "openh264dec";
  if (f) gst_object_unref(f);

  gchar *desc = g_strdup_printf(
      "udpsrc port=%d caps=\"application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96\" "
      "  ! rtpjitterbuffer name=jb latency=%d do-lost=true ! rtph264depay ! h264parse ! %s ! videoconvert "
      "  ! textoverlay name=osd valignment=top halignment=left font-desc=\"Sans 14\" shaded-background=true "
      "    text=\"aguardando...\" "
      "  ! videoconvert ! autovideosink",
      porta, latencia, dec);

  GError *err = NULL;
  GstElement *pipeline = gst_parse_launch(desc, &err);
  g_free(desc);
  if (!pipeline || err) {
    g_printerr("[RX] Pipeline inválido: %s\n", err ? err->message : "?");
    g_clear_error(&err);
    if (pipeline) gst_object_unref(pipeline);
    return EXIT_FAILURE;
  }
  app.jb  = gst_bin_get_by_name(GST_BIN(pipeline), "jb");
  app.osd = gst_bin_get_by_name(GST_BIN(pipeline), "osd");

  GstPad *pad = gst_element_get_static_pad(app.osd, "video_sink");
  gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, conta_quadro, &app, NULL);
  gst_object_unref(pad);

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_timeout_add_seconds(1, atualiza_osd, &app);
  g_unix_signal_add(SIGINT, on_sigint, &app);

  g_print("[RX] Porta %d, latência %d ms, decoder %s\n", porta, latencia, dec);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(app.jb);
  gst_object_unref(app.osd);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
