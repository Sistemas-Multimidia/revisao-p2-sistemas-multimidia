/*
 * q5_rx_audio_grava.c — Solução da Questão 5
 *
 * Recebe Opus/RTP, toca e grava em Ogg sem recodificar.
 *
 *   udpsrc -> rtpjitterbuffer -> rtpopusdepay -> tee ─┬─ queue -> opusdec -> audioconvert -> audioresample -> autoaudiosink
 *                                                     └─ queue -> opusparse -> oggmux -> filesink
 *
 * O tee fica DEPOIS do depayloader e ANTES do decoder: o ramo de gravação recebe o
 * Opus já comprimido (audio/x-opus) e só troca o "envelope" (RTP -> Ogg).
 * Para terminar sem corromper o arquivo: EOS -> o oggmux escreve o fim -> mensagem EOS no bus.
 *
 * Uso: ./q5_rx_audio_grava [porta=5002] [saida=gravacao.ogg] [duracao_s=0]
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <glib-unix.h>

typedef struct {
  GstElement *pipeline;
  GMainLoop  *loop;
  gboolean    parando;
} App;

static void parar(App *app) {
  if (app->parando) {                     /* segundo Ctrl+C: sai sem esperar */
    g_main_loop_quit(app->loop);
    return;
  }
  app->parando = TRUE;
  g_print("[RX] Enviando EOS para finalizar o arquivo...\n");
  gst_element_send_event(app->pipeline, gst_event_new_eos());
}

static gboolean on_timer(gpointer data)  { parar(data); return G_SOURCE_REMOVE; }
static gboolean on_sigint(gpointer data) { parar(data); return G_SOURCE_CONTINUE; }

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer data) {
  App *app = data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[RX] Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(app->loop);
      break;
    }
    case GST_MESSAGE_EOS:                 /* chega só depois que TODOS os sinks receberam o EOS */
      g_print("[RX] arquivo finalizado.\n");
      g_main_loop_quit(app->loop);
      break;
    default: break;
  }
  return TRUE;
}

int main(int argc, char *argv[]) {
  App app = {0};
  gint         porta   = argc > 1 ? atoi(argv[1]) : 5002;
  const gchar *saida   = argc > 2 ? argv[2] : "gravacao.ogg";
  guint        duracao = argc > 3 ? (guint) atoi(argv[3]) : 0;
  gst_init(&argc, &argv);

  app.pipeline       = gst_pipeline_new("q5");
  GstElement *src    = gst_element_factory_make("udpsrc", NULL);
  GstElement *jitter = gst_element_factory_make("rtpjitterbuffer", NULL);
  GstElement *depay  = gst_element_factory_make("rtpopusdepay", NULL);
  GstElement *tee    = gst_element_factory_make("tee", NULL);
  /* ramo de reprodução */
  GstElement *q_play = gst_element_factory_make("queue", NULL);
  GstElement *dec    = gst_element_factory_make("opusdec", NULL);
  GstElement *conv   = gst_element_factory_make("audioconvert", NULL);
  GstElement *resamp = gst_element_factory_make("audioresample", NULL);
  GstElement *alto   = gst_element_factory_make("autoaudiosink", NULL);
  /* ramo de gravação */
  GstElement *q_rec  = gst_element_factory_make("queue", NULL);
  GstElement *parse  = gst_element_factory_make("opusparse", NULL);
  GstElement *mux    = gst_element_factory_make("oggmux", NULL);
  GstElement *arq    = gst_element_factory_make("filesink", NULL);
  if (!app.pipeline || !src || !jitter || !depay || !tee || !q_play || !dec || !conv || !resamp ||
      !alto || !q_rec || !parse || !mux || !arq) {
    g_printerr("Elemento ausente (opusparse vem do gst-plugins-bad).\n");
    return EXIT_FAILURE;
  }

  GstCaps *caps = gst_caps_from_string("application/x-rtp,media=audio,clock-rate=48000,"
                                       "encoding-name=OPUS,payload=96");
  g_object_set(src, "port", porta, "caps", caps, NULL);
  gst_caps_unref(caps);
  g_object_set(jitter, "latency", 200, NULL);
  g_object_set(dec, "plc", TRUE, NULL);
  g_object_set(arq, "location", saida, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), src, jitter, depay, tee, q_play, dec, conv, resamp, alto,
                   q_rec, parse, mux, arq, NULL);

  /* Ligar de cima para baixo (fonte -> tee -> ramos). gst_element_link pede sozinho um
   * pad "src_%u" do tee; o pipeline libera esses pads quando é destruído. */
  if (!gst_element_link_many(src, jitter, depay, tee, NULL) ||
      !gst_element_link_many(tee, q_play, dec, conv, resamp, alto, NULL) ||
      !gst_element_link_many(tee, q_rec, parse, mux, arq, NULL)) {
    g_printerr("Falha ao ligar os elementos.\n");
    gst_object_unref(app.pipeline);
    return EXIT_FAILURE;
  }

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_unix_signal_add(SIGINT, on_sigint, &app);
  if (duracao > 0) g_timeout_add_seconds(duracao, on_timer, &app);

  g_print("[RX] Porta %d -> tocando e gravando em %s%s\n", porta, saida,
          duracao ? "" : " (Ctrl+C para terminar)");
  if (gst_element_set_state(app.pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
    g_printerr("[RX] Não foi possível iniciar.\n");
  else
    g_main_loop_run(app.loop);

  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
