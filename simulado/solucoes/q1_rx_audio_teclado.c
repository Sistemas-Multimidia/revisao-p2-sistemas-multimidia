/*
 * q1_rx_audio_teclado.c — Solução da Questão 1
 *
 * Receptor de áudio L16 da aula + controle pelo teclado (GIOChannel no stdin).
 *
 *   udpsrc(caps L16) -> rtpjitterbuffer -> rtpL16depay -> queue -> audioconvert
 *        -> audioresample -> volume -> autoaudiosink
 *
 * Teclas (+ Enter):  +  -  (volume)   m (mudo)   s (estatísticas)   q (sair)
 *
 * Uso: ./q1_rx_audio_teclado [porta=5000] [latencia_ms=200]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <unistd.h>
#include <glib-unix.h>

typedef struct {
  GstElement *pipeline, *jitter, *volume;
  GMainLoop  *loop;
  guint       in_id;     /* watch do teclado (0 = removido) */
} App;

static void mostrar_volume(App *app) {
  gdouble v; gboolean mudo;
  g_object_get(app->volume, "volume", &v, "mute", &mudo, NULL);
  g_print("[VOL] %.2f (mudo: %s)\n", v, mudo ? "sim" : "não");
}

static void mostrar_stats(App *app) {
  GstStructure *st = NULL;
  g_object_get(app->jitter, "stats", &st, NULL);
  if (!st) return;
  guint64 pushed = 0, lost = 0, late = 0;
  gst_structure_get_uint64(st, "num-pushed", &pushed);
  gst_structure_get_uint64(st, "num-lost", &lost);
  gst_structure_get_uint64(st, "num-late", &late);
  g_print("[STATS] pushed=%" G_GUINT64_FORMAT " lost=%" G_GUINT64_FORMAT " late=%" G_GUINT64_FORMAT "\n",
          pushed, lost, late);
  gst_structure_free(st);
}

/* Um comando por caractere; ignora espaços e o '\n' do Enter. */
static void tratar_tecla(App *app, gchar c) {
  gdouble v; gboolean mudo;
  g_object_get(app->volume, "volume", &v, "mute", &mudo, NULL);
  switch (c) {
    case '+': g_object_set(app->volume, "volume", MIN(v + 0.1, 2.0), NULL); mostrar_volume(app); break;
    case '-': g_object_set(app->volume, "volume", MAX(v - 0.1, 0.0), NULL); mostrar_volume(app); break;
    case 'm': g_object_set(app->volume, "mute", !mudo, NULL);               mostrar_volume(app); break;
    case 's': mostrar_stats(app); break;
    case 'q': g_print("[RX] Saindo.\n"); g_main_loop_quit(app->loop); break;
    default: break;
  }
}

/* Chamado pelo main loop quando há uma linha no stdin: não bloqueia o áudio. */
static gboolean on_stdin(GIOChannel *ch, GIOCondition cond, gpointer data) {
  App *app = data;
  if (cond & (G_IO_HUP | G_IO_ERR)) { app->in_id = 0; return G_SOURCE_REMOVE; }
  gchar *linha = NULL;
  GIOStatus s = g_io_channel_read_line(ch, &linha, NULL, NULL, NULL);
  if (s == G_IO_STATUS_EOF || s == G_IO_STATUS_ERROR) { app->in_id = 0; return G_SOURCE_REMOVE; }  /* stdin fechado */
  for (gchar *p = linha; p && *p; p++) tratar_tecla(app, *p);
  g_free(linha);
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

static gboolean on_sigint(gpointer data) {
  g_main_loop_quit(((App *) data)->loop);
  return G_SOURCE_REMOVE;
}

int main(int argc, char *argv[]) {
  App app = {0};
  gint  porta    = argc > 1 ? atoi(argv[1]) : 5000;
  guint latencia = argc > 2 ? (guint) atoi(argv[2]) : 200;
  gst_init(&argc, &argv);

  app.pipeline        = gst_pipeline_new("q1");
  GstElement *src     = gst_element_factory_make("udpsrc", NULL);
  app.jitter          = gst_element_factory_make("rtpjitterbuffer", NULL);
  GstElement *depay   = gst_element_factory_make("rtpL16depay", NULL);
  GstElement *fila    = gst_element_factory_make("queue", NULL);
  GstElement *conv    = gst_element_factory_make("audioconvert", NULL);
  GstElement *resamp  = gst_element_factory_make("audioresample", NULL);
  app.volume          = gst_element_factory_make("volume", NULL);
  GstElement *sink    = gst_element_factory_make("autoaudiosink", NULL);
  if (!app.pipeline || !src || !app.jitter || !depay || !fila || !conv || !resamp || !app.volume || !sink) {
    g_printerr("Elemento ausente.\n");
    return EXIT_FAILURE;
  }

  /* As mesmas caps do transmissor da aula (rtpL16pay, 44,1 kHz, estéreo, pt 96). */
  GstCaps *caps = gst_caps_from_string("application/x-rtp,media=audio,clock-rate=44100,encoding-name=L16,"
                                       "encoding-params=(string)2,channels=2,payload=96");
  g_object_set(src, "port", porta, "caps", caps, NULL);
  gst_caps_unref(caps);
  g_object_set(app.jitter, "latency", latencia, "do-lost", TRUE, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), src, app.jitter, depay, fila, conv, resamp, app.volume, sink, NULL);
  if (!gst_element_link_many(src, app.jitter, depay, fila, conv, resamp, app.volume, sink, NULL)) {
    g_printerr("Falha ao ligar os elementos.\n");
    gst_object_unref(app.pipeline);
    return EXIT_FAILURE;
  }

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_unix_signal_add(SIGINT, on_sigint, &app);

  GIOChannel *in = g_io_channel_unix_new(STDIN_FILENO);
  app.in_id = g_io_add_watch(in, G_IO_IN | G_IO_HUP | G_IO_ERR, on_stdin, &app);

  g_print("[RX] Porta %d, latência %u ms. Comandos: + - m s q (com Enter)\n", porta, latencia);
  if (gst_element_set_state(app.pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
    g_printerr("[RX] Não foi possível iniciar (porta em uso?).\n");
  else
    g_main_loop_run(app.loop);

  mostrar_stats(&app);
  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  if (app.in_id) g_source_remove(app.in_id);
  g_io_channel_unref(in);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
