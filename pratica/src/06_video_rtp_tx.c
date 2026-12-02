/*
 * 06_video_rtp_tx.c — Transmissor de vídeo H.264 sobre RTP/UDP
 *
 *   fonte -> videoconvert -> videoscale -> videorate -> capsfilter(I420 WxH@FPS)
 *         -> queue(leaky) -> x264enc(zerolatency) -> rtph264pay(pt=96, config-interval=-1) -> udpsink
 *
 * Diferença para o 08 (MPEG-TS): aqui o H.264 vai direto no RTP (RFC 6184), sem contêiner.
 * O receptor precisa conhecer as caps RTP (clock-rate 90000, encoding-name H264, payload 96).
 *
 * Uso: ./06_video_rtp_tx [host=127.0.0.1] [porta=5004] [fonte=test|cam] [bitrate_kbps=800] [largura=640] [altura=360] [fps=25]
 *   ./06_video_rtp_tx 127.0.0.1 5004 test
 *   ./06_video_rtp_tx 192.168.0.20 5004 cam 1500 1280 720 30
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <string.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  GMainLoop *loop = data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[TX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      if (dbg) g_printerr("[TX] Debug: %s\n", dbg);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(loop);
      break;
    }
    case GST_MESSAGE_WARNING: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_warning(msg, &err, &dbg);
      g_printerr("[TX] Aviso: %s\n", err->message);
      g_clear_error(&err); g_free(dbg);
      break;
    }
    case GST_MESSAGE_EOS:
      g_print("[TX] EOS\n");
      g_main_loop_quit(loop);
      break;
    default: break;
  }
  return TRUE;
}

/* Probe na saída do payloader: conta pacotes e bytes para estimar a taxa enviada */
static guint64 pkts = 0, bytes = 0;
static GstPadProbeReturn count_probe(GstPad *pad, GstPadProbeInfo *info, gpointer data) {
  GstBuffer *buf = GST_PAD_PROBE_INFO_BUFFER(info);
  if (buf) { pkts++; bytes += gst_buffer_get_size(buf); }
  return GST_PAD_PROBE_OK;
}

static gboolean print_rate(gpointer data) {
  static guint64 last_bytes = 0;
  g_print("[TX] pacotes=%" G_GUINT64_FORMAT "  taxa=%.0f kbit/s\n",
          pkts, (bytes - last_bytes) * 8.0 / 1000.0 / 2.0);
  last_bytes = bytes;
  return G_SOURCE_CONTINUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer data) {
  g_print("\n[TX] Ctrl+C\n");
  g_main_loop_quit(data);
  return G_SOURCE_REMOVE;
}
#endif

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);

  const gchar *host  = argc > 1 ? argv[1] : "127.0.0.1";
  gint port          = argc > 2 ? atoi(argv[2]) : 5004;
  const gchar *fonte = argc > 3 ? argv[3] : "test";
  guint bitrate      = argc > 4 ? (guint) atoi(argv[4]) : 800;
  gint width         = argc > 5 ? atoi(argv[5]) : 640;
  gint height        = argc > 6 ? atoi(argv[6]) : 360;
  gint fps           = argc > 7 ? atoi(argv[7]) : 25;

  GstElement *pipeline = gst_pipeline_new("video-rtp-tx");
  GstElement *src;
  if (strcmp(fonte, "cam") == 0) {
    src = gst_element_factory_make("autovideosrc", "fonte");          /* webcam (v4l2src no Linux) */
  } else {
    src = gst_element_factory_make("videotestsrc", "fonte");
    if (src) {
      g_object_set(src, "is-live", TRUE, NULL);
      gst_util_set_object_arg(G_OBJECT(src), "pattern", "ball");
    }
  }
  GstElement *conv    = gst_element_factory_make("videoconvert", "conv");
  GstElement *scale   = gst_element_factory_make("videoscale",   "scale");
  GstElement *rate    = gst_element_factory_make("videorate",    "rate");
  GstElement *filter  = gst_element_factory_make("capsfilter",   "formato");
  GstElement *overlay = gst_element_factory_make("timeoverlay",  "relogio");
  GstElement *queue   = gst_element_factory_make("queue",        "fila");

  /* Encoder: x264enc (plugins-ugly); se não existir, tenta openh264enc */
  gboolean x264 = TRUE;
  GstElement *enc = gst_element_factory_make("x264enc", "encoder");
  if (!enc) { x264 = FALSE; enc = gst_element_factory_make("openh264enc", "encoder"); }

  GstElement *pay  = gst_element_factory_make("rtph264pay", "pay");
  GstElement *sink = gst_element_factory_make("udpsink",    "rede");

  if (!pipeline || !src || !conv || !scale || !rate || !filter || !overlay || !queue || !enc || !pay || !sink) {
    g_printerr("[TX] Elemento ausente (x264enc/openh264enc? gst-plugins-good?).\n");
    return EXIT_FAILURE;
  }

  GstCaps *caps = gst_caps_new_simple("video/x-raw",
                                      "format", G_TYPE_STRING, "I420",
                                      "width", G_TYPE_INT, width,
                                      "height", G_TYPE_INT, height,
                                      "framerate", GST_TYPE_FRACTION, fps, 1, NULL);
  g_object_set(filter, "caps", caps, NULL);
  gst_caps_unref(caps);

  /* Fila pequena que descarta quadros antigos se o encoder atrasar (prioriza latência) */
  g_object_set(queue, "max-size-buffers", 3, "max-size-bytes", 0, "max-size-time", (guint64) 0, NULL);
  gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");

  if (x264) {
    gst_util_set_object_arg(G_OBJECT(enc), "tune", "zerolatency");   /* sem B-frames, sem lookahead */
    gst_util_set_object_arg(G_OBJECT(enc), "speed-preset", "ultrafast");
    g_object_set(enc, "bitrate", bitrate,                            /* kbit/s */
                      "key-int-max", fps,                            /* 1 keyframe por segundo */
                      NULL);
  } else {
    g_object_set(enc, "bitrate", bitrate * 1000, NULL);              /* openh264enc usa bit/s */
  }

  /* config-interval=-1: reenviar SPS/PPS a cada IDR -> receptor que entra depois consegue decodificar */
  g_object_set(pay, "pt", 96, "config-interval", -1, NULL);

  g_object_set(sink, "host", host, "port", port,
                     "sync", FALSE, "async", FALSE, NULL);          /* fonte live: não sincronizar no sink */

  gst_bin_add_many(GST_BIN(pipeline), src, conv, scale, rate, filter, overlay, queue, enc, pay, sink, NULL);
  if (!gst_element_link_many(src, conv, scale, rate, filter, overlay, queue, enc, pay, sink, NULL)) {
    g_printerr("[TX] Falha ao ligar os elementos.\n");
    return EXIT_FAILURE;
  }

  GstPad *pay_src = gst_element_get_static_pad(pay, "src");
  gst_pad_add_probe(pay_src, GST_PAD_PROBE_TYPE_BUFFER, count_probe, NULL, NULL);
  gst_object_unref(pay_src);

  GMainLoop *loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, loop);
  g_timeout_add_seconds(2, print_rate, NULL);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, loop);
#endif

  g_print("[TX] H.264/RTP -> %s:%d  fonte=%s  %dx%d@%d  %u kbit/s  encoder=%s\n",
          host, port, fonte, width, height, fps, bitrate, x264 ? "x264enc" : "openh264enc");
  g_print("[TX] Receptor: ./07_video_rtp_rx %d\n", port);

  if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    g_printerr("[TX] Não foi possível iniciar o pipeline.\n");
    return EXIT_FAILURE;
  }
  g_main_loop_run(loop);

  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(loop);
  return EXIT_SUCCESS;
}
