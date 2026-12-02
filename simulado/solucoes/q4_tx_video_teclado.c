/*
 * q4_tx_video_teclado.c — Solução da Questão 4
 *
 * Transmissor H.264/RTP (par do 07_video_rtp_rx) com mudanças em tempo de execução.
 *
 *   videotestsrc -> videobalance -> videoconvert -> videoscale -> capsfilter(I420 640x360@25)
 *     -> timeoverlay -> queue(leaky) -> x264enc -> rtph264pay -> udpsink
 *
 * Teclas (+ Enter): p (padrão)  + - (bitrate)  c (cor/P&B)  q (sair)
 * Funciona sem reiniciar porque "pattern", "bitrate" e "saturation" podem mudar em PLAYING
 * (x264enc: "changeable in ... PLAYING state" no gst-inspect-1.0).
 *
 * Uso: ./q4_tx_video_teclado [host=127.0.0.1] [porta=5004] [bitrate_kbps=800]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <unistd.h>
#include <glib-unix.h>

static const gchar *PADROES[] = { "ball", "smpte", "snow", "pinwheel" };
#define N_PADROES G_N_ELEMENTS(PADROES)

typedef struct {
  GstElement *pipeline, *src, *balance, *enc;
  GMainLoop  *loop;
  guint       padrao, in_id;
  guint64     bytes;          /* somados pela probe na saída do payloader */
} App;

static GstPadProbeReturn conta_bytes(GstPad *pad, GstPadProbeInfo *info, gpointer data) {
  App *app = data;
  GstBuffer *buf = GST_PAD_PROBE_INFO_BUFFER(info);
  __atomic_add_fetch(&app->bytes, gst_buffer_get_size(buf), __ATOMIC_RELAXED);
  return GST_PAD_PROBE_OK;
}

static gboolean mede_taxa(gpointer data) {   /* chamado a cada 2 s */
  App *app = data;
  guint64 b = __atomic_exchange_n(&app->bytes, 0, __ATOMIC_RELAXED);
  guint br;
  g_object_get(app->enc, "bitrate", &br, NULL);
  g_print("[TX] taxa medida=%.0f kbit/s (configurada=%u)\n", b * 8 / 2.0 / 1000.0, br);
  return G_SOURCE_CONTINUE;
}

static void tratar_tecla(App *app, gchar c) {
  guint br; gdouble sat;
  switch (c) {
    case 'p':
      app->padrao = (app->padrao + 1) % N_PADROES;
      gst_util_set_object_arg(G_OBJECT(app->src), "pattern", PADROES[app->padrao]);  /* enum pelo nome */
      g_print("[TX] padrão=%s\n", PADROES[app->padrao]);
      break;
    case '+': case '-':
      g_object_get(app->enc, "bitrate", &br, NULL);
      br = c == '+' ? MIN(br + 200, 5000u) : MAX(br, 300u) - 200;   /* limita a 100..5000 */
      g_object_set(app->enc, "bitrate", br, NULL);
      g_print("[TX] bitrate=%u kbit/s\n", br);
      break;
    case 'c':
      g_object_get(app->balance, "saturation", &sat, NULL);
      g_object_set(app->balance, "saturation", sat > 0.5 ? 0.0 : 1.0, NULL);
      g_print("[TX] %s\n", sat > 0.5 ? "preto e branco" : "colorido");
      break;
    case 'q':
      g_print("[TX] Saindo.\n");
      g_main_loop_quit(app->loop);
      break;
    default: break;
  }
}

static gboolean on_stdin(GIOChannel *ch, GIOCondition cond, gpointer data) {
  App *app = data;
  gchar *linha = NULL;
  if (!(cond & (G_IO_HUP | G_IO_ERR)) &&
      g_io_channel_read_line(ch, &linha, NULL, NULL, NULL) == G_IO_STATUS_NORMAL) {
    for (gchar *p = linha; *p; p++) tratar_tecla(app, *p);
    g_free(linha);
    return G_SOURCE_CONTINUE;
  }
  app->in_id = 0;                       /* stdin fechado: para de observar */
  return G_SOURCE_REMOVE;
}

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  App *app = data;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *err = NULL; gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    g_printerr("[TX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
    g_clear_error(&err); g_free(dbg);
    g_main_loop_quit(app->loop);
  }
  return TRUE;
}

static gboolean on_sigint(gpointer data) { g_main_loop_quit(((App *) data)->loop); return G_SOURCE_REMOVE; }

int main(int argc, char *argv[]) {
  App app = {0};
  const gchar *host    = argc > 1 ? argv[1] : "127.0.0.1";
  gint         porta   = argc > 2 ? atoi(argv[2]) : 5004;
  guint        bitrate = argc > 3 ? (guint) atoi(argv[3]) : 800;
  gst_init(&argc, &argv);

  app.pipeline        = gst_pipeline_new("q4");
  app.src             = gst_element_factory_make("videotestsrc", NULL);
  app.balance         = gst_element_factory_make("videobalance", NULL);
  GstElement *conv    = gst_element_factory_make("videoconvert", NULL);
  GstElement *scale   = gst_element_factory_make("videoscale", NULL);
  GstElement *filtro  = gst_element_factory_make("capsfilter", NULL);
  GstElement *relogio = gst_element_factory_make("timeoverlay", NULL);
  GstElement *fila    = gst_element_factory_make("queue", NULL);
  app.enc             = gst_element_factory_make("x264enc", NULL);
  GstElement *pay     = gst_element_factory_make("rtph264pay", NULL);
  GstElement *sink    = gst_element_factory_make("udpsink", NULL);
  if (!app.pipeline || !app.src || !app.balance || !conv || !scale || !filtro || !relogio || !fila ||
      !app.enc || !pay || !sink) {
    g_printerr("Elemento ausente (x264enc vem do gst-plugins-ugly).\n");
    return EXIT_FAILURE;
  }

  g_object_set(app.src, "is-live", TRUE, NULL);
  gst_util_set_object_arg(G_OBJECT(app.src), "pattern", PADROES[0]);
  GstCaps *caps = gst_caps_from_string("video/x-raw,format=I420,width=640,height=360,framerate=25/1");
  g_object_set(filtro, "caps", caps, NULL);
  gst_caps_unref(caps);
  g_object_set(fila, "max-size-buffers", 3, NULL);
  gst_util_set_object_arg(G_OBJECT(fila), "leaky", "downstream");
  gst_util_set_object_arg(G_OBJECT(app.enc), "tune", "zerolatency");
  gst_util_set_object_arg(G_OBJECT(app.enc), "speed-preset", "ultrafast");
  g_object_set(app.enc, "bitrate", bitrate, "key-int-max", 25, NULL);
  g_object_set(pay, "pt", 96, "config-interval", -1, NULL);
  g_object_set(sink, "host", host, "port", porta, "sync", FALSE, "async", FALSE, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), app.src, app.balance, conv, scale, filtro, relogio, fila,
                   app.enc, pay, sink, NULL);
  if (!gst_element_link_many(app.src, app.balance, conv, scale, filtro, relogio, fila, app.enc, pay, sink, NULL)) {
    g_printerr("Falha ao ligar os elementos.\n");
    gst_object_unref(app.pipeline);
    return EXIT_FAILURE;
  }

  GstPad *pad = gst_element_get_static_pad(pay, "src");
  gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, conta_bytes, &app, NULL);
  gst_object_unref(pad);

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_timeout_add_seconds(2, mede_taxa, &app);
  g_unix_signal_add(SIGINT, on_sigint, &app);
  GIOChannel *in = g_io_channel_unix_new(STDIN_FILENO);
  app.in_id = g_io_add_watch(in, G_IO_IN | G_IO_HUP | G_IO_ERR, on_stdin, &app);

  g_print("[TX] H.264/RTP -> %s:%d, %u kbit/s. Comandos: p + - c q (com Enter)\n", host, porta, bitrate);
  gst_element_set_state(app.pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  if (app.in_id) g_source_remove(app.in_id);
  g_io_channel_unref(in);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
