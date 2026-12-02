/*
 * q2_av_tx.c — Solução da Questão 2 (transmissor)
 *
 * Áudio Opus (pt 97) na porta P e vídeo H.264 (pt 96) na porta P+2, no mesmo pipeline.
 * Montado com gst_parse_launch: é o jeito mais rápido de escrever na prova e o texto
 * é o mesmo que se testa antes com gst-launch-1.0.
 *
 * Uso: ./q2_av_tx [host=127.0.0.1] [porta_audio=5000]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <glib-unix.h>

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer loop) {
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *err = NULL; gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    g_printerr("[TX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
    g_clear_error(&err); g_free(dbg);
    g_main_loop_quit(loop);
  } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
    g_main_loop_quit(loop);
  }
  return TRUE;
}

static gboolean on_sigint(gpointer loop) { g_main_loop_quit(loop); return G_SOURCE_REMOVE; }

int main(int argc, char *argv[]) {
  const gchar *host  = argc > 1 ? argv[1] : "127.0.0.1";
  gint         porta = argc > 2 ? atoi(argv[2]) : 5000;
  gst_init(&argc, &argv);

  /* Dois ramos independentes no mesmo pipeline: cada linha começa numa fonte.
   * sync=false async=false nos udpsink: fontes ao vivo já ditam o ritmo. */
  gchar *desc = g_strdup_printf(
      "audiotestsrc is-live=true wave=sine freq=440 "
      "  ! audioconvert ! audioresample ! opusenc bitrate=64000 "
      "  ! rtpopuspay pt=97 ! udpsink host=%s port=%d sync=false async=false "
      "videotestsrc is-live=true pattern=ball "
      "  ! videoconvert ! videoscale ! video/x-raw,format=I420,width=640,height=360,framerate=25/1 "
      "  ! timeoverlay ! queue max-size-buffers=3 leaky=downstream "
      "  ! x264enc tune=zerolatency speed-preset=ultrafast bitrate=800 key-int-max=25 "
      "  ! rtph264pay pt=96 config-interval=-1 ! udpsink host=%s port=%d sync=false async=false",
      host, porta, host, porta + 2);

  GError *err = NULL;
  GstElement *pipeline = gst_parse_launch(desc, &err);
  g_free(desc);
  if (!pipeline || err) {          /* elemento ausente ou erro de sintaxe */
    g_printerr("[TX] Pipeline inválido: %s\n", err ? err->message : "?");
    g_clear_error(&err);
    if (pipeline) gst_object_unref(pipeline);
    return EXIT_FAILURE;
  }

  GMainLoop *loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, loop);
  g_unix_signal_add(SIGINT, on_sigint, loop);

  g_print("[TX] Áudio Opus -> %s:%d   Vídeo H.264 -> %s:%d\n", host, porta, host, porta + 2);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_main_loop_run(loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(loop);
  return EXIT_SUCCESS;
}
