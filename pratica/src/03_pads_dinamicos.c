/*
 * 03_pads_dinamicos.c — Player de arquivo com uridecodebin (pads "sometimes" + sinal pad-added)
 *
 *                   ┌─(áudio)─> queue -> audioconvert -> audioresample -> volume -> autoaudiosink
 *   uridecodebin ───┤
 *                   └─(vídeo)─> queue -> videoconvert -> videobalance -> autovideosink
 *
 * O uridecodebin só sabe quais trilhas o arquivo tem depois de começar a lê-lo;
 * por isso os pads de saída aparecem em tempo de execução e são ligados no callback.
 * Também mostra: query de duração/posição e seek ao chegar no fim (repetição em loop).
 *
 * Uso: ./03_pads_dinamicos <arquivo-ou-URI> [volume=1.0] [saturacao=1.0] [loop=0|1]
 *   ./03_pads_dinamicos ~/Videos/sintel_trailer-480p.webm 0.5 0 1
 *   ./03_pads_dinamicos https://gstreamer.freedesktop.org/data/media/sintel_trailer-480p.webm
 */
#include <gst/gst.h>
#include <stdlib.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

typedef struct {
  GstElement *pipeline;
  GstElement *audio_queue;   /* entrada do ramo de áudio */
  GstElement *video_queue;   /* entrada do ramo de vídeo */
  GMainLoop  *loop;
  gboolean    repetir;
} App;

static void on_pad_added(GstElement *src, GstPad *new_pad, App *app) {
  GstCaps *caps = gst_pad_get_current_caps(new_pad);
  if (!caps) caps = gst_pad_query_caps(new_pad, NULL);
  const gchar *type = gst_structure_get_name(gst_caps_get_structure(caps, 0));

  GstElement *destino = NULL;
  if (g_str_has_prefix(type, "audio/x-raw"))      destino = app->audio_queue;
  else if (g_str_has_prefix(type, "video/x-raw")) destino = app->video_queue;

  if (destino) {
    GstPad *sink_pad = gst_element_get_static_pad(destino, "sink");
    if (gst_pad_is_linked(sink_pad))
      g_print("Já existe uma trilha '%s' ligada; ignorando.\n", type);
    else if (GST_PAD_LINK_FAILED(gst_pad_link(new_pad, sink_pad)))
      g_printerr("Falha ao ligar '%s'.\n", type);
    else
      g_print("Trilha ligada: %s\n", type);
    gst_object_unref(sink_pad);
  } else {
    g_print("Trilha ignorada: %s\n", type);
  }
  gst_caps_unref(caps);
}

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer user_data) {
  App *app = user_data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(app->loop);
      break;
    }
    case GST_MESSAGE_EOS:
      if (app->repetir) {                       /* volta ao início: seek para 0 */
        g_print("\nFim do arquivo: repetindo.\n");
        gst_element_seek_simple(app->pipeline, GST_FORMAT_TIME,
                                GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, 0);
      } else {
        g_print("\nFim do arquivo (EOS).\n");
        g_main_loop_quit(app->loop);
      }
      break;
    default: break;
  }
  return TRUE;
}

static gboolean print_progress(gpointer user_data) {
  App *app = user_data;
  gint64 pos = 0, dur = 0;
  if (gst_element_query_position(app->pipeline, GST_FORMAT_TIME, &pos) &&
      gst_element_query_duration(app->pipeline, GST_FORMAT_TIME, &dur))
    g_print("%" GST_TIME_FORMAT " / %" GST_TIME_FORMAT "\r", GST_TIME_ARGS(pos), GST_TIME_ARGS(dur));
  return G_SOURCE_CONTINUE;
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

  if (argc < 2) {
    g_printerr("Uso: %s <arquivo-ou-URI> [volume] [saturacao] [loop]\n", argv[0]);
    return EXIT_FAILURE;
  }
  gdouble volume = argc > 2 ? g_ascii_strtod(argv[2], NULL) : 1.0;
  gdouble sat    = argc > 3 ? g_ascii_strtod(argv[3], NULL) : 1.0;
  app.repetir    = argc > 4 && atoi(argv[4]) != 0;

  gchar *uri = gst_uri_is_valid(argv[1]) ? g_strdup(argv[1]) : gst_filename_to_uri(argv[1], NULL);
  if (!uri) { g_printerr("Caminho inválido.\n"); return EXIT_FAILURE; }

  app.pipeline         = gst_pipeline_new("player");
  GstElement *decode   = gst_element_factory_make("uridecodebin",  "decode");
  app.audio_queue      = gst_element_factory_make("queue",         "fila_audio");
  GstElement *aconv    = gst_element_factory_make("audioconvert",  "aconv");
  GstElement *aresamp  = gst_element_factory_make("audioresample", "aresample");
  GstElement *vol      = gst_element_factory_make("volume",        "volume");
  GstElement *asink    = gst_element_factory_make("autoaudiosink", "som");
  app.video_queue      = gst_element_factory_make("queue",         "fila_video");
  GstElement *vconv    = gst_element_factory_make("videoconvert",  "vconv");
  GstElement *balance  = gst_element_factory_make("videobalance",  "cores");
  GstElement *vsink    = gst_element_factory_make("autovideosink", "tela");

  if (!app.pipeline || !decode || !app.audio_queue || !aconv || !aresamp || !vol || !asink ||
      !app.video_queue || !vconv || !balance || !vsink) {
    g_printerr("Elemento ausente.\n");
    return EXIT_FAILURE;
  }

  g_object_set(decode, "uri", uri, NULL);
  g_object_set(vol, "volume", volume, NULL);
  g_object_set(balance, "saturation", sat, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), decode, app.audio_queue, aconv, aresamp, vol, asink,
                   app.video_queue, vconv, balance, vsink, NULL);

  /* Os ramos são ligados agora; a ligação decode -> ramo acontece no pad-added */
  if (!gst_element_link_many(app.audio_queue, aconv, aresamp, vol, asink, NULL) ||
      !gst_element_link_many(app.video_queue, vconv, balance, vsink, NULL)) {
    g_printerr("Falha ao ligar os ramos.\n");
    return EXIT_FAILURE;
  }
  g_signal_connect(decode, "pad-added", G_CALLBACK(on_pad_added), &app);

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_timeout_add(500, print_progress, &app);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, &app);
#endif

  g_print("Tocando %s\n", uri);
  gst_element_set_state(app.pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  g_free(uri);
  return EXIT_SUCCESS;
}
