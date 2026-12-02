/*
 * 02_pipeline_manual.c — Pipeline montado elemento por elemento, com capsfilter e propriedades
 *
 *   videotestsrc(pattern) -> capsfilter(WxH @ FPS) -> videobalance -> timeoverlay -> videoconvert -> autovideosink
 *
 * Mostra: factory_make, g_object_set, enum por nome (gst_util_set_object_arg), caps,
 *         bin_add_many, link_many, bus watch + GMainLoop, timer periódico consultando posição.
 *
 * Uso: ./02_pipeline_manual [pattern=ball] [largura=640] [altura=480] [fps=30] [saturacao=1.0]
 *   pattern: smpte, snow, black, white, red, green, blue, checkers-8, circular, blink, ball, ...
 *            (lista completa: gst-inspect-1.0 videotestsrc)
 *   saturacao=0 -> preto e branco (filtro usado na atividade anterior da disciplina)
 */
#include <gst/gst.h>
#include <stdlib.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  GMainLoop *loop = data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(loop);
      break;
    }
    case GST_MESSAGE_EOS:
      g_main_loop_quit(loop);
      break;
    default: break;
  }
  return TRUE;
}

/* Timer: imprime a posição do pipeline a cada segundo (query de posição) */
static gboolean print_position(gpointer data) {
  gint64 pos = 0;
  if (gst_element_query_position(GST_ELEMENT(data), GST_FORMAT_TIME, &pos))
    g_print("posição: %" GST_TIME_FORMAT "\r", GST_TIME_ARGS(pos));
  return G_SOURCE_CONTINUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer data) {
  g_main_loop_quit(data);
  return G_SOURCE_REMOVE;
}
#endif

int main(int argc, char *argv[]) {
  const gchar *pattern = argc > 1 ? argv[1] : "ball";
  gint width  = argc > 2 ? atoi(argv[2]) : 640;
  gint height = argc > 3 ? atoi(argv[3]) : 480;
  gint fps    = argc > 4 ? atoi(argv[4]) : 30;
  gdouble sat = argc > 5 ? g_ascii_strtod(argv[5], NULL) : 1.0;

  gst_init(&argc, &argv);

  GstElement *pipeline = gst_pipeline_new("video");
  GstElement *src      = gst_element_factory_make("videotestsrc",  "fonte");
  GstElement *filter   = gst_element_factory_make("capsfilter",    "formato");
  GstElement *balance  = gst_element_factory_make("videobalance",  "cores");
  GstElement *overlay  = gst_element_factory_make("timeoverlay",   "relogio");
  GstElement *conv     = gst_element_factory_make("videoconvert",  "conv");
  GstElement *sink     = gst_element_factory_make("autovideosink", "tela");
  if (!pipeline || !src || !filter || !balance || !overlay || !conv || !sink) {
    g_printerr("Elemento ausente.\n");
    return EXIT_FAILURE;
  }

  /* Propriedade do tipo enum: pode ser definida pelo nome ("ball") com gst_util_set_object_arg */
  gst_util_set_object_arg(G_OBJECT(src), "pattern", pattern);
  g_object_set(src, "is-live", TRUE, NULL);

  /* Caps: força resolução e taxa de quadros (equivale a "! video/x-raw,width=..,height=..,framerate=../1 !") */
  GstCaps *caps = gst_caps_new_simple("video/x-raw",
                                      "width", G_TYPE_INT, width,
                                      "height", G_TYPE_INT, height,
                                      "framerate", GST_TYPE_FRACTION, fps, 1,
                                      NULL);
  g_object_set(filter, "caps", caps, NULL);
  gst_caps_unref(caps);

  g_object_set(balance, "saturation", sat, NULL);        /* 0 = cinza, 1 = normal, 2 = saturado */
  gst_util_set_object_arg(G_OBJECT(overlay), "halignment", "right");
  gst_util_set_object_arg(G_OBJECT(overlay), "valignment", "bottom");

  gst_bin_add_many(GST_BIN(pipeline), src, filter, balance, overlay, conv, sink, NULL);
  if (!gst_element_link_many(src, filter, balance, overlay, conv, sink, NULL)) {
    g_printerr("Falha ao ligar os elementos (caps incompatíveis?).\n");
    gst_object_unref(pipeline);
    return EXIT_FAILURE;
  }

  GMainLoop *loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_call, loop);
  g_timeout_add_seconds(1, print_position, pipeline);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, loop);
#endif

  g_print("pattern=%s %dx%d@%d saturação=%.1f\n", pattern, width, height, fps, sat);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);
  g_main_loop_run(loop);

  g_print("\nEncerrando.\n");
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(pipeline);
  g_main_loop_unref(loop);
  return EXIT_SUCCESS;
}
