/*
 * 05_audio_rtp_rx.c — Receptor de áudio RTP/UDP com jitter buffer e diagnóstico de perdas
 *
 * Base: receptor.c da disciplina. Adaptação: codec selecionável (l16 | opus | pcmu).
 *
 *   udpsrc(caps RTP) -> rtpjitterbuffer(latency) -> depayloader -> [decoder] -> queue
 *        -> audioconvert -> audioresample -> volume -> autoaudiosink
 *
 * Diagnóstico (igual ao trabalho):
 *   [LOSS]  do-lost=TRUE            -> evento GstRTPPacketLost (pad probe no depayloader)
 *   [DROP]  post-drop-messages=TRUE -> mensagem de bus "drop-msg" (too-late / drop-on-latency)
 *   [STATS] propriedade "stats" lida a cada 2 s (pushed, lost, late, dup, avg-jitter)
 *
 * Uso: ./05_audio_rtp_rx [porta=5000] [latencia_ms=200] [codec=l16|opus|pcmu] [volume=1.0]
 */
#include <gst/gst.h>
#include <stdlib.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

#define STATS_INTERVAL_S 2

typedef struct {
  GstElement *pipeline;
  GstElement *jitterbuffer;
  GMainLoop  *loop;
  gboolean    receiving;
} App;

/* ---------- [LOSS]: evento downstream gerado pelo jitterbuffer (do-lost) ---------- */
static GstPadProbeReturn lost_probe(GstPad *pad, GstPadProbeInfo *info, gpointer user_data) {
  GstEvent *ev = GST_PAD_PROBE_INFO_EVENT(info);
  if (GST_EVENT_TYPE(ev) == GST_EVENT_CUSTOM_DOWNSTREAM) {
    const GstStructure *s = gst_event_get_structure(ev);
    if (s && gst_structure_has_name(s, "GstRTPPacketLost")) {
      guint seqnum = 0; guint64 duration = 0;
      gst_structure_get_uint(s, "seqnum", &seqnum);
      gst_structure_get_uint64(s, "duration", &duration);
      g_printerr("[LOSS] seqnum=%u duração=%.1f ms\n", seqnum, (double) duration / GST_MSECOND);
    }
  }
  return GST_PAD_PROBE_OK;
}

/* ---------- Primeiro pacote recebido ---------- */
static GstPadProbeReturn first_packet_probe(GstPad *pad, GstPadProbeInfo *info, gpointer user_data) {
  App *app = user_data;
  if (!app->receiving) { app->receiving = TRUE; g_print("[RX] Recebendo pacotes RTP.\n"); }
  return GST_PAD_PROBE_OK;
}

/* ---------- [STATS]: leitura periódica ---------- */
static gboolean print_stats(gpointer user_data) {
  App *app = user_data;
  GstStructure *st = NULL;
  g_object_get(app->jitterbuffer, "stats", &st, NULL);
  if (st) {
    guint64 pushed = 0, lost = 0, late = 0, dup = 0, jitter = 0;
    gst_structure_get_uint64(st, "num-pushed", &pushed);
    gst_structure_get_uint64(st, "num-lost", &lost);
    gst_structure_get_uint64(st, "num-late", &late);
    gst_structure_get_uint64(st, "num-duplicates", &dup);
    gst_structure_get_uint64(st, "avg-jitter", &jitter);           /* em ns */
    double taxa = pushed + lost ? 100.0 * lost / (pushed + lost) : 0.0;
    g_print("[STATS] pushed=%" G_GUINT64_FORMAT " lost=%" G_GUINT64_FORMAT " (%.1f%%) late=%" G_GUINT64_FORMAT
            " dup=%" G_GUINT64_FORMAT " jitter=%.2f ms\n",
            pushed, lost, taxa, late, dup, jitter / 1e6);
    gst_structure_free(st);
  }
  return G_SOURCE_CONTINUE;
}

/* ---------- Bus ---------- */
static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer user_data) {
  App *app = user_data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[RX] Erro em %s: %s\n[RX] Debug: %s\n", GST_OBJECT_NAME(msg->src), err->message, dbg ? dbg : "-");
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(app->loop);
      break;
    }
    case GST_MESSAGE_EOS:
      g_main_loop_quit(app->loop);
      break;
    case GST_MESSAGE_ELEMENT: {
      const GstStructure *s = gst_message_get_structure(msg);
      if (s && gst_structure_has_name(s, "drop-msg")) {                 /* [DROP] */
        guint seqnum = 0;
        gst_structure_get_uint(s, "seqnum", &seqnum);
        const gchar *reason = gst_structure_get_string(s, "reason");
        g_printerr("[DROP] seqnum=%u motivo=%s\n", seqnum, reason ? reason : "?");
      } else if (s && gst_structure_has_name(s, "GstUDPSrcTimeout")) {  /* udpsrc timeout */
        g_printerr(app->receiving ? "[RX] Fluxo interrompido (sem pacotes).\n"
                                  : "[RX] Aguardando pacotes... (transmissor ativo?)\n");
        app->receiving = FALSE;
      }
      break;
    }
    case GST_MESSAGE_STATE_CHANGED:
      if (GST_MESSAGE_SRC(msg) == GST_OBJECT(app->pipeline)) {
        GstState old_s, new_s;
        gst_message_parse_state_changed(msg, &old_s, &new_s, NULL);
        g_print("[RX] Pipeline: %s -> %s\n", gst_element_state_get_name(old_s), gst_element_state_get_name(new_s));
        if (new_s == GST_STATE_PLAYING) {                               /* latência total do pipeline */
          GstQuery *q = gst_query_new_latency();
          if (gst_element_query(app->pipeline, q)) {
            gboolean live; GstClockTime min_lat, max_lat;
            gst_query_parse_latency(q, &live, &min_lat, &max_lat);
            g_print("[RX] Latência do pipeline: %" G_GUINT64_FORMAT " ms\n", min_lat / GST_MSECOND);
          }
          gst_query_unref(q);
        }
      }
      break;
    default: break;
  }
  return TRUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer user_data) {
  App *app = user_data;
  g_print("\n[RX] Ctrl+C — estatísticas finais:\n");
  print_stats(app);
  g_main_loop_quit(app->loop);
  return G_SOURCE_REMOVE;
}
#endif

int main(int argc, char *argv[]) {
  App app = {0};
  gint         port    = argc > 1 ? atoi(argv[1]) : 5000;
  guint        latency = argc > 2 ? (guint) atoi(argv[2]) : 200;
  const gchar *codec   = argc > 3 ? argv[3] : "l16";
  gdouble      volume  = argc > 4 ? g_ascii_strtod(argv[4], NULL) : 1.0;

  gst_init(&argc, &argv);

  /* ----- Caps RTP: UDP não descreve o formato, então informamos aqui.
   *       Precisam casar com o transmissor (veja a linha "[TX] Caps RTP"). ----- */
  const gchar *rtp_caps, *depay_name, *dec_name = NULL;
  if (g_strcmp0(codec, "l16") == 0) {
    rtp_caps = "application/x-rtp,media=audio,clock-rate=44100,encoding-name=L16,"
               "encoding-params=(string)2,channels=2,payload=96";
    depay_name = "rtpL16depay";
  } else if (g_strcmp0(codec, "opus") == 0) {
    rtp_caps = "application/x-rtp,media=audio,clock-rate=48000,encoding-name=OPUS,payload=96";
    depay_name = "rtpopusdepay"; dec_name = "opusdec";
  } else if (g_strcmp0(codec, "pcmu") == 0) {
    rtp_caps = "application/x-rtp,media=audio,clock-rate=8000,encoding-name=PCMU,payload=0";
    depay_name = "rtppcmudepay"; dec_name = "mulawdec";
  } else {
    g_printerr("Codec inválido '%s' (use l16, opus ou pcmu).\n", codec);
    return EXIT_FAILURE;
  }

  GstElement *src      = gst_element_factory_make("udpsrc",          "rede");
  app.jitterbuffer     = gst_element_factory_make("rtpjitterbuffer", "jitter");
  GstElement *depay    = gst_element_factory_make(depay_name,        "depay");
  GstElement *decoder  = dec_name ? gst_element_factory_make(dec_name, "decoder") : NULL;
  GstElement *queue    = gst_element_factory_make("queue",           "fila");
  GstElement *conv     = gst_element_factory_make("audioconvert",    "conv");
  GstElement *resample = gst_element_factory_make("audioresample",   "resample");
  GstElement *vol      = gst_element_factory_make("volume",          "volume");
  GstElement *sink     = gst_element_factory_make("autoaudiosink",   "saida");
  app.pipeline         = gst_pipeline_new("rx-audio");

  if (!app.pipeline || !src || !app.jitterbuffer || !depay || (dec_name && !decoder) ||
      !queue || !conv || !resample || !vol || !sink) {
    g_printerr("Elemento ausente (verifique gst-plugins-base/good e o plugin do codec).\n");
    return EXIT_FAILURE;
  }

  GstCaps *caps = gst_caps_from_string(rtp_caps);
  g_object_set(src, "port", port, "caps", caps, "timeout", (guint64) (3 * GST_SECOND), NULL);
  gst_caps_unref(caps);

  g_object_set(app.jitterbuffer,
               "latency", latency,               /* janela de espera/reordenação (ms) */
               "do-lost", TRUE,                  /* -> [LOSS] */
               "post-drop-messages", TRUE,       /* -> [DROP] */
               NULL);
  if (decoder && g_strcmp0(dec_name, "opusdec") == 0)
    g_object_set(decoder, "plc", TRUE, NULL);    /* Opus: ocultação de perda de pacotes */
  g_object_set(vol, "volume", volume, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), src, app.jitterbuffer, depay, queue, conv, resample, vol, sink, NULL);
  if (decoder) gst_bin_add(GST_BIN(app.pipeline), decoder);

  gboolean ok = decoder
      ? gst_element_link_many(src, app.jitterbuffer, depay, decoder, queue, conv, resample, vol, sink, NULL)
      : gst_element_link_many(src, app.jitterbuffer, depay, queue, conv, resample, vol, sink, NULL);
  if (!ok) { g_printerr("Falha ao ligar os elementos.\n"); gst_object_unref(app.pipeline); return EXIT_FAILURE; }

  /* Probes */
  GstPad *pad = gst_element_get_static_pad(src, "src");
  gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, first_packet_probe, &app, NULL);
  gst_object_unref(pad);
  pad = gst_element_get_static_pad(depay, "sink");
  gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, lost_probe, NULL, NULL);
  gst_object_unref(pad);

  /* Execução */
  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
  g_timeout_add_seconds(STATS_INTERVAL_S, print_stats, &app);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, &app);
#endif

  g_print("[RX] Porta UDP %d  codec=%s  latency=%u ms  volume=%.2f\n", port, codec, latency, volume);
  if (gst_element_set_state(app.pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    g_printerr("[RX] Não foi possível iniciar (porta %d em uso?).\n", port);
    GstMessage *m = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
    if (m) { bus_call(bus, m, &app); gst_message_unref(m); }
  } else {
    g_main_loop_run(app.loop);
  }

  gst_element_set_state(app.pipeline, GST_STATE_NULL);
  gst_bus_remove_watch(bus);
  gst_object_unref(bus);
  gst_object_unref(app.pipeline);
  g_main_loop_unref(app.loop);
  return EXIT_SUCCESS;
}
