/*
 * 08_video_mpegts_tx.c — Transmissor da Parte 2 da aula: H.264 em MPEG-TS sobre UDP
 *
 *   videotestsrc(ball)|autovideosrc -> videoconvert -> videoscale -> videorate
 *     -> capsfilter(I420 640x360@25) -> queue(max 3, leaky downstream)
 *     -> x264enc(zerolatency, ultrafast, 500 kbps, key-int-max=25)
 *     -> h264parse(config-interval=-1) -> mpegtsmux(alignment=7) -> udpsink(sync=false, async=false)
 *
 * Mesma cadeia do branch feature/interface-grafica do repositório da aula, escrita em C.
 * alignment=7: 7 pacotes TS de 188 B = 1316 B por datagrama (cabe no MTU de 1500 B).
 * Aqui NÃO há RTP: o MPEG-TS vai direto no UDP (sem número de sequência RTP; o TS
 * tem só o continuity_counter de 4 bits por PID).
 *
 * Uso: ./08_video_mpegts_tx [host=127.0.0.1] [porta=5000] [fonte=test|cam] [bitrate_kbps=500]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <string.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

#define WIDTH  640
#define HEIGHT 360
#define FPS    25

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  GMainLoop *loop = data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[TX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(loop);
      break;
    }
    case GST_MESSAGE_EOS:
      g_main_loop_quit(loop);
      break;
    case GST_MESSAGE_STATE_CHANGED:
      if (GST_IS_PIPELINE(GST_MESSAGE_SRC(msg))) {      /* só as mudanças do pipeline inteiro */
        GstState old_s, new_s;
        gst_message_parse_state_changed(msg, &old_s, &new_s, NULL);
        g_print("[TX] Estado: %s -> %s\n", gst_element_state_get_name(old_s),
                gst_element_state_get_name(new_s));
      }
      break;
    default: break;
  }
  return TRUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer data) {
  g_main_loop_quit(data);
  return G_SOURCE_REMOVE;
}
#endif

static GstElement *make(const gchar *factory, const gchar *name) {
  GstElement *e = gst_element_factory_make(factory, name);
  if (!e) g_printerr("[TX] Elemento '%s' não encontrado (gst-inspect-1.0 %s)\n", factory, factory);
  return e;
}

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);

  const gchar *host  = argc > 1 ? argv[1] : "127.0.0.1";
  gint port          = argc > 2 ? atoi(argv[2]) : 5000;
  const gchar *fonte = argc > 3 ? argv[3] : "test";
  guint bitrate      = argc > 4 ? (guint) atoi(argv[4]) : 500;

  gboolean cam = strcmp(fonte, "cam") == 0;
  GstElement *pipeline = gst_pipeline_new("mpegts-tx");
  GstElement *src    = make(cam ? "autovideosrc" : "videotestsrc", "fonte");
  GstElement *conv   = make("videoconvert", "conv");
  GstElement *scale  = make("videoscale",   "scale");
  GstElement *rate   = make("videorate",    "rate");
  GstElement *filter = make("capsfilter",   "formato");
  GstElement *queue  = make("queue",        "fila");
  GstElement *enc    = make("x264enc",      "encoder");
  GstElement *parse  = make("h264parse",    "parse");
  GstElement *mux    = make("mpegtsmux",    "mux");
  GstElement *sink   = make("udpsink",      "rede");
  if (!pipeline || !src || !conv || !scale || !rate || !filter || !queue || !enc || !parse || !mux || !sink)
    return EXIT_FAILURE;

  if (!cam) {
    gst_util_set_object_arg(G_OBJECT(src), "pattern", "ball");
    g_object_set(src, "is-live", TRUE, NULL);
  }

  GstCaps *caps = gst_caps_from_string("video/x-raw,format=I420,width=640,height=360,framerate=25/1");
  g_object_set(filter, "caps", caps, NULL);
  gst_caps_unref(caps);

  g_object_set(queue, "max-size-buffers", 3, "max-size-bytes", 0, "max-size-time", (guint64) 0, NULL);
  gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");

  gst_util_set_object_arg(G_OBJECT(enc), "tune", "zerolatency");
  gst_util_set_object_arg(G_OBJECT(enc), "speed-preset", "ultrafast");
  g_object_set(enc, "bitrate", bitrate, "key-int-max", FPS, NULL);

  g_object_set(parse, "config-interval", -1, NULL);       /* SPS/PPS antes de cada IDR */
  g_object_set(mux, "alignment", 7, NULL);                /* 7 x 188 = 1316 B por datagrama */
  g_object_set(sink, "host", host, "port", port, "sync", FALSE, "async", FALSE, NULL);

  gst_bin_add_many(GST_BIN(pipeline), src, conv, scale, rate, filter, queue, enc, parse, mux, sink, NULL);
  if (!gst_element_link_many(src, conv, scale, rate, filter, queue, enc, parse, mux, sink, NULL)) {
    g_printerr("[TX] Falha ao ligar os elementos.\n");
    return EXIT_FAILURE;
  }

  GMainLoop *loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, loop);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, loop);
#endif

  g_print("[TX] MPEG-TS/UDP -> %s:%d  %s  %dx%d@%d  %u kbit/s\n",
          host, port, cam ? "câmera" : "videotestsrc(ball)", WIDTH, HEIGHT, FPS, bitrate);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_main_loop_run(loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(loop);
  return EXIT_SUCCESS;
}
