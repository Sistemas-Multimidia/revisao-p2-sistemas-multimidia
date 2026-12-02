/*
 * 10_tee_gravacao.c — Um fluxo, três destinos: pré-visualização, arquivo e rede (tee + request pads)
 *
 *   videotestsrc|autovideosrc -> videoconvert -> timeoverlay -> tee_raw
 *       tee_raw ─> queue -> videoconvert -> autovideosink                    (pré-visualização local)
 *       tee_raw ─> queue -> x264enc -> h264parse -> tee_h264
 *                          tee_h264 ─> queue -> mux (mp4/mkv/ts) -> filesink (gravação)
 *                          tee_h264 ─> queue -> rtph264pay -> udpsink       (transmissão RTP)
 *
 * Pontos de prova:
 *  - tee tem pads "request" (src_%u): pedidos com gst_element_request_pad_simple() e liberados no fim.
 *  - Cada ramo depois do tee PRECISA de uma queue (thread própria), senão um ramo trava os outros.
 *  - O MP4 só fica válido se o mux receber EOS (escreve o índice "moov"). Por isso o Ctrl+C
 *    envia EOS e o programa espera a mensagem EOS no bus antes de ir para NULL.
 *
 * Uso: ./10_tee_gravacao [saida=gravacao.mp4] [duracao_s=0(=até Ctrl+C)] [host=127.0.0.1] [porta=5004] [fonte=test|cam]
 *   A extensão escolhe o mux: .mp4 -> mp4mux, .mkv -> matroskamux, .ts -> mpegtsmux.
 *   O ramo de rede é compatível com ./07_video_rtp_rx 5004
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <string.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

typedef struct {
  GstElement *pipeline;
  GMainLoop  *loop;
  gboolean    eos_enviado;
  GPtrArray  *request_pads;   /* pads pedidos aos tees, liberados no final */
} App;

/* Liga tee -> elemento usando um request pad explícito (o que a prova costuma cobrar) */
static gboolean link_tee(App *app, GstElement *tee, GstElement *dest) {
#if GST_CHECK_VERSION(1, 20, 0)
  GstPad *tee_pad = gst_element_request_pad_simple(tee, "src_%u");
#else
  GstPad *tee_pad = gst_element_get_request_pad(tee, "src_%u");
#endif
  GstPad *sink_pad = gst_element_get_static_pad(dest, "sink");
  gboolean ok = tee_pad && sink_pad && gst_pad_link(tee_pad, sink_pad) == GST_PAD_LINK_OK;
  if (ok) {
    g_print("Ligado %s:%s -> %s\n", GST_OBJECT_NAME(tee), GST_PAD_NAME(tee_pad), GST_OBJECT_NAME(dest));
    g_ptr_array_add(app->request_pads, gst_object_ref(tee_pad));
  }
  if (sink_pad) gst_object_unref(sink_pad);
  if (tee_pad) gst_object_unref(tee_pad);
  return ok;
}

static void enviar_eos(App *app) {
  if (app->eos_enviado) return;
  app->eos_enviado = TRUE;
  g_print("\nEnviando EOS para finalizar o arquivo...\n");
  gst_element_send_event(app->pipeline, gst_event_new_eos());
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
      g_print("EOS recebido: arquivo finalizado.\n");
      g_main_loop_quit(app->loop);
      break;
    default: break;
  }
  return TRUE;
}

static gboolean on_timer(gpointer user_data) {
  enviar_eos(user_data);
  return G_SOURCE_REMOVE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer user_data) {
  App *app = user_data;
  if (app->eos_enviado) g_main_loop_quit(app->loop);   /* segundo Ctrl+C: sai sem esperar */
  else enviar_eos(app);
  return G_SOURCE_CONTINUE;
}
#endif

static const gchar *mux_para(const gchar *arquivo) {
  if (g_str_has_suffix(arquivo, ".mkv")) return "matroskamux";
  if (g_str_has_suffix(arquivo, ".ts"))  return "mpegtsmux";
  return "mp4mux";
}

int main(int argc, char *argv[]) {
  App app = {0};
  gst_init(&argc, &argv);

  const gchar *saida = argc > 1 ? argv[1] : "gravacao.mp4";
  guint duracao      = argc > 2 ? (guint) atoi(argv[2]) : 0;
  const gchar *host  = argc > 3 ? argv[3] : "127.0.0.1";
  gint port          = argc > 4 ? atoi(argv[4]) : 5004;
  gboolean cam       = argc > 5 && strcmp(argv[5], "cam") == 0;

  app.request_pads = g_ptr_array_new_with_free_func(gst_object_unref);
  app.pipeline = gst_pipeline_new("tee-gravacao");

  /* Tronco comum */
  GstElement *src      = gst_element_factory_make(cam ? "autovideosrc" : "videotestsrc", "fonte");
  GstElement *conv     = gst_element_factory_make("videoconvert", "conv");
  GstElement *filter   = gst_element_factory_make("capsfilter",   "formato");
  GstElement *overlay  = gst_element_factory_make("timeoverlay",  "relogio");
  GstElement *tee_raw  = gst_element_factory_make("tee",          "tee_raw");
  /* Ramo 1: pré-visualização */
  GstElement *q_prev   = gst_element_factory_make("queue",        "fila_preview");
  GstElement *conv2    = gst_element_factory_make("videoconvert", "conv_preview");
  GstElement *vsink    = gst_element_factory_make("autovideosink","preview");
  /* Ramo 2: codificação (uma vez só) e novo tee */
  GstElement *q_enc    = gst_element_factory_make("queue",        "fila_encoder");
  GstElement *enc      = gst_element_factory_make("x264enc",      "encoder");
  GstElement *parse    = gst_element_factory_make("h264parse",    "parse");
  GstElement *tee_h264 = gst_element_factory_make("tee",          "tee_h264");
  /* Ramo 2a: arquivo */
  GstElement *q_file   = gst_element_factory_make("queue",        "fila_arquivo");
  GstElement *mux      = gst_element_factory_make(mux_para(saida), "mux");
  GstElement *fsink    = gst_element_factory_make("filesink",     "arquivo");
  /* Ramo 2b: rede */
  GstElement *q_net    = gst_element_factory_make("queue",        "fila_rede");
  GstElement *pay      = gst_element_factory_make("rtph264pay",   "pay");
  GstElement *usink    = gst_element_factory_make("udpsink",      "rede");

  if (!app.pipeline || !src || !conv || !filter || !overlay || !tee_raw || !q_prev || !conv2 || !vsink ||
      !q_enc || !enc || !parse || !tee_h264 || !q_file || !mux || !fsink || !q_net || !pay || !usink) {
    g_printerr("Elemento ausente (x264enc? %s?).\n", mux_para(saida));
    return EXIT_FAILURE;
  }

  if (!cam) {
    g_object_set(src, "is-live", TRUE, NULL);
    gst_util_set_object_arg(G_OBJECT(src), "pattern", "smpte");
  }
  GstCaps *caps = gst_caps_from_string("video/x-raw,width=640,height=360,framerate=25/1");
  g_object_set(filter, "caps", caps, NULL);
  gst_caps_unref(caps);

  gst_util_set_object_arg(G_OBJECT(enc), "tune", "zerolatency");
  gst_util_set_object_arg(G_OBJECT(enc), "speed-preset", "ultrafast");
  g_object_set(enc, "bitrate", 800, "key-int-max", 25, NULL);
  g_object_set(parse, "config-interval", -1, NULL);
  g_object_set(fsink, "location", saida, NULL);
  g_object_set(pay, "pt", 96, "config-interval", -1, NULL);
  g_object_set(usink, "host", host, "port", port, "sync", FALSE, "async", FALSE, NULL);
  g_object_set(vsink, "sync", FALSE, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), src, conv, filter, overlay, tee_raw, q_prev, conv2, vsink,
                   q_enc, enc, parse, tee_h264, q_file, mux, fsink, q_net, pay, usink, NULL);

  /* ORDEM IMPORTA: ligue de montante para jusante. Se "queue -> mp4mux" for ligado antes de a
   * queue estar conectada ao tee, as caps ainda são ANY e o gst_element_link pede ao mux
   * o primeiro pad compatível, que é de ÁUDIO (audio_%u); depois o tee -> queue falha com
   * "no common format". Alternativa: gst_element_link_pads(q_file, "src", mux, "video_%u"). */
  gboolean ok = gst_element_link_many(src, conv, filter, overlay, tee_raw, NULL)
             && link_tee(&app, tee_raw, q_prev)                       /* saídas do tee: request pads */
             && link_tee(&app, tee_raw, q_enc)
             && gst_element_link_many(q_prev, conv2, vsink, NULL)
             && gst_element_link_many(q_enc, enc, parse, tee_h264, NULL)
             && link_tee(&app, tee_h264, q_file)
             && link_tee(&app, tee_h264, q_net)
             && gst_element_link_many(q_file, mux, fsink, NULL)       /* agora a queue já "sabe" que é H.264 */
             && gst_element_link_many(q_net, pay, usink, NULL);
  if (!ok) {
    g_printerr("Falha ao ligar o pipeline.\n");
    return EXIT_FAILURE;
  }

  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  if (duracao > 0) g_timeout_add_seconds(duracao, on_timer, &app);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, &app);
#endif

  g_print("Gravando em %s (%s), transmitindo RTP para %s:%d. %s\n", saida, mux_para(saida), host, port,
          duracao ? "Para sozinho no tempo indicado." : "Ctrl+C para finalizar.");
  gst_element_set_state(app.pipeline, GST_STATE_PLAYING);
  g_main_loop_run(app.loop);

  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  /* Devolve os request pads aos tees */
  for (guint i = 0; i < app.request_pads->len; i++) {
    GstPad *p = g_ptr_array_index(app.request_pads, i);
    GstElement *tee = gst_pad_get_parent_element(p);
    gst_element_release_request_pad(tee, p);
    gst_object_unref(tee);
  }
  g_ptr_array_free(app.request_pads, TRUE);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
