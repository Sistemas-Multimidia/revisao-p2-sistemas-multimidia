/*
 * q2_av_rx.c — Solução da Questão 2 (receptor)
 *
 * Recebe áudio Opus na porta P e vídeo H.264 na porta P+2, cada um com o seu
 * rtpjitterbuffer (nomeados "jb_audio" e "jb_video" para achar com gst_bin_get_by_name).
 *
 * Uso: ./q2_av_rx [porta_audio=5000] [latencia_ms=200]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <glib-unix.h>

typedef struct {
  GstElement *jb_audio, *jb_video;
  GMainLoop  *loop;
} App;

static void ler(GstElement *jb, guint64 *pushed, guint64 *lost) {
  GstStructure *st = NULL;
  *pushed = *lost = 0;
  g_object_get(jb, "stats", &st, NULL);
  if (!st) return;
  gst_structure_get_uint64(st, "num-pushed", pushed);
  gst_structure_get_uint64(st, "num-lost", lost);
  gst_structure_free(st);
}

static gboolean stats(gpointer data) {
  App *app = data;
  guint64 ap, al, vp, vl;
  ler(app->jb_audio, &ap, &al);
  ler(app->jb_video, &vp, &vl);
  g_print("[STATS] audio pushed=%" G_GUINT64_FORMAT " lost=%" G_GUINT64_FORMAT
          " | video pushed=%" G_GUINT64_FORMAT " lost=%" G_GUINT64_FORMAT "\n", ap, al, vp, vl);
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
  gint porta    = argc > 1 ? atoi(argv[1]) : 5000;
  gint latencia = argc > 2 ? atoi(argv[2]) : 200;
  gst_init(&argc, &argv);

  /* Decodificador H.264: avdec_h264 (libav) se existir, senão openh264dec. */
  GstElementFactory *f = gst_element_factory_find("avdec_h264");
  const gchar *dec = f ? "avdec_h264" : "openh264dec";
  if (f) gst_object_unref(f);

  /* As caps de cada udpsrc precisam casar com o payloader correspondente do transmissor. */
  gchar *desc = g_strdup_printf(
      "udpsrc port=%d caps=\"application/x-rtp,media=audio,clock-rate=48000,encoding-name=OPUS,payload=97\" "
      "  ! rtpjitterbuffer name=jb_audio latency=%d do-lost=true ! rtpopusdepay ! opusdec plc=true "
      "  ! audioconvert ! audioresample ! autoaudiosink "
      "udpsrc port=%d caps=\"application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96\" "
      "  ! rtpjitterbuffer name=jb_video latency=%d do-lost=true ! rtph264depay ! h264parse ! %s "
      "  ! videoconvert ! autovideosink",
      porta, latencia, porta + 2, latencia, dec);

  GError *err = NULL;
  GstElement *pipeline = gst_parse_launch(desc, &err);
  g_free(desc);
  if (!pipeline || err) {
    g_printerr("[RX] Pipeline inválido: %s\n", err ? err->message : "?");
    g_clear_error(&err);
    if (pipeline) gst_object_unref(pipeline);
    return EXIT_FAILURE;
  }
  app.jb_audio = gst_bin_get_by_name(GST_BIN(pipeline), "jb_audio");
  app.jb_video = gst_bin_get_by_name(GST_BIN(pipeline), "jb_video");

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_timeout_add_seconds(2, stats, &app);
  g_unix_signal_add(SIGINT, on_sigint, &app);

  g_print("[RX] Áudio na porta %d, vídeo na porta %d, decoder %s\n", porta, porta + 2, dec);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  stats(&app);
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(app.jb_audio);          /* gst_bin_get_by_name devolve referência nova */
  gst_object_unref(app.jb_video);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
