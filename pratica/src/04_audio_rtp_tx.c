/*
 * 04_audio_rtp_tx.c — Transmissor de áudio RTP/UDP com codec selecionável
 *
 * Base: transmissor.c da disciplina (L16 PCM). Adaptação: Opus e PCMU (G.711).
 *
 *   fonte -> audioconvert -> audioresample -> capsfilter -> [encoder] -> payloader -> udpsink
 *
 *   l16 : capsfilter(S16BE, 44100 Hz, 2 canais)            -> rtpL16pay  pt=96   (~1411 kbps, sem compressão)
 *   opus: capsfilter(48000 Hz, 2 canais) -> opusenc         -> rtpopuspay pt=96   (~64 kbps)
 *   pcmu: capsfilter(S16LE, 8000 Hz, 1 canal) -> mulawenc   -> rtppcmupay pt=0    (64 kbps, telefonia G.711)
 *
 * Uso: ./04_audio_rtp_tx [host=127.0.0.1] [porta=5000] [fonte=test|mic|<arquivo/URI>] [codec=l16|opus|pcmu]
 * Par: ./05_audio_rtp_rx [porta] [latencia_ms] [codec]   (inicie o receptor primeiro)
 */
#include <gst/gst.h>
#include <stdlib.h>
#include <string.h>
#ifdef G_OS_UNIX
#include <glib-unix.h>
#endif

typedef struct {
  GstElement *pipeline;
  GstElement *convert;     /* entrada do ramo de áudio */
  GstElement *payloader;
  GMainLoop  *loop;
} App;

/* ---------- Bus ---------- */
static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer user_data) {
  App *app = user_data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      g_printerr("[TX] Erro em %s: %s\n[TX] Debug: %s\n", GST_OBJECT_NAME(msg->src), err->message, dbg ? dbg : "-");
      g_clear_error(&err); g_free(dbg);
      g_main_loop_quit(app->loop);
      break;
    }
    case GST_MESSAGE_EOS:
      g_print("[TX] Fim do fluxo (EOS).\n");
      g_main_loop_quit(app->loop);
      break;
    case GST_MESSAGE_STATE_CHANGED:
      if (GST_MESSAGE_SRC(msg) == GST_OBJECT(app->pipeline)) {
        GstState old_s, new_s;
        gst_message_parse_state_changed(msg, &old_s, &new_s, NULL);
        g_print("[TX] Pipeline: %s -> %s\n", gst_element_state_get_name(old_s), gst_element_state_get_name(new_s));
        if (new_s == GST_STATE_PLAYING) {
          /* Caps RTP negociados: é exatamente o que o receptor precisa declarar no udpsrc */
          GstPad *pad = gst_element_get_static_pad(app->payloader, "src");
          GstCaps *caps = gst_pad_get_current_caps(pad);
          if (caps) {
            gchar *s = gst_caps_to_string(caps);
            g_print("[TX] Caps RTP: %s\n", s);
            g_free(s);
            gst_caps_unref(caps);
          }
          gst_object_unref(pad);
        }
      }
      break;
    default: break;
  }
  return TRUE;
}

#ifdef G_OS_UNIX
static gboolean on_sigint(gpointer user_data) {
  g_print("\n[TX] Ctrl+C\n");
  g_main_loop_quit(((App *) user_data)->loop);
  return G_SOURCE_REMOVE;
}
#endif

/* ---------- Fonte dinâmica (arquivo): liga só o pad de áudio ---------- */
static void on_pad_added(GstElement *src, GstPad *new_pad, App *app) {
  GstCaps *caps = gst_pad_get_current_caps(new_pad);
  if (!caps) caps = gst_pad_query_caps(new_pad, NULL);
  const gchar *type = gst_structure_get_name(gst_caps_get_structure(caps, 0));

  if (g_str_has_prefix(type, "audio/x-raw")) {
    GstPad *sink_pad = gst_element_get_static_pad(app->convert, "sink");
    if (!gst_pad_is_linked(sink_pad) && GST_PAD_LINK_FAILED(gst_pad_link(new_pad, sink_pad)))
      g_printerr("[TX] Falha ao ligar o pad de áudio.\n");
    else
      g_print("[TX] Pad de áudio ligado (%s).\n", type);
    gst_object_unref(sink_pad);
  } else {
    g_print("[TX] Ignorando pad '%s'.\n", type);
  }
  gst_caps_unref(caps);
}

int main(int argc, char *argv[]) {
  App app = {0};
  const gchar *host  = argc > 1 ? argv[1] : "127.0.0.1";
  gint         port  = argc > 2 ? atoi(argv[2]) : 5000;
  const gchar *fonte = argc > 3 ? argv[3] : "test";
  const gchar *codec = argc > 4 ? argv[4] : "l16";

  gst_init(&argc, &argv);

  if (port <= 0 || port > 65535) { g_printerr("Porta inválida.\n"); return EXIT_FAILURE; }

  /* ----- Escolha do codec ----- */
  const gchar *raw_caps, *enc_name = NULL, *pay_name;
  gint pt;
  if (g_strcmp0(codec, "l16") == 0) {
    /* L16 = PCM 16 bits big-endian (ordem de rede), RFC 3551 */
    raw_caps = "audio/x-raw,format=S16BE,layout=interleaved,rate=44100,channels=2";
    pay_name = "rtpL16pay"; pt = 96;
  } else if (g_strcmp0(codec, "opus") == 0) {
    raw_caps = "audio/x-raw,rate=48000,channels=2";
    enc_name = "opusenc"; pay_name = "rtpopuspay"; pt = 96;
  } else if (g_strcmp0(codec, "pcmu") == 0) {
    raw_caps = "audio/x-raw,format=S16LE,rate=8000,channels=1";
    enc_name = "mulawenc"; pay_name = "rtppcmupay"; pt = 0;   /* PT estático 0 = PCMU */
  } else {
    g_printerr("Codec inválido '%s' (use l16, opus ou pcmu).\n", codec);
    return EXIT_FAILURE;
  }

  /* ----- Fonte ----- */
  GstElement *source;
  gboolean dynamic = FALSE;
  if (g_strcmp0(fonte, "test") == 0) {
    source = gst_element_factory_make("audiotestsrc", "fonte");
    if (source) g_object_set(source, "is-live", TRUE, "freq", 440.0, NULL);
  } else if (g_strcmp0(fonte, "mic") == 0) {
    source = gst_element_factory_make("autoaudiosrc", "fonte");
  } else {
    source = gst_element_factory_make("uridecodebin", "fonte");
    dynamic = TRUE;
    gchar *uri = gst_uri_is_valid(fonte) ? g_strdup(fonte) : gst_filename_to_uri(fonte, NULL);
    if (source && uri) g_object_set(source, "uri", uri, NULL);
    g_free(uri);
  }

  /* ----- Ramo de áudio ----- */
  app.convert             = gst_element_factory_make("audioconvert",  "conv");
  GstElement *resample    = gst_element_factory_make("audioresample", "resample");
  GstElement *capsfilter  = gst_element_factory_make("capsfilter",    "formato");
  GstElement *encoder     = enc_name ? gst_element_factory_make(enc_name, "encoder") : NULL;
  app.payloader           = gst_element_factory_make(pay_name,        "pay");
  GstElement *sink        = gst_element_factory_make("udpsink",       "rede");
  app.pipeline            = gst_pipeline_new("tx-audio");

  if (!app.pipeline || !source || !app.convert || !resample || !capsfilter ||
      (enc_name && !encoder) || !app.payloader || !sink) {
    g_printerr("Elemento ausente (verifique gst-plugins-base/good e o plugin do codec).\n");
    return EXIT_FAILURE;
  }

  GstCaps *caps = gst_caps_from_string(raw_caps);
  g_object_set(capsfilter, "caps", caps, NULL);
  gst_caps_unref(caps);

  if (encoder && g_strcmp0(enc_name, "opusenc") == 0)
    g_object_set(encoder, "bitrate", 64000, NULL);            /* bit/s */

  g_object_set(app.payloader, "pt", pt, NULL);
  g_object_set(sink, "host", host, "port", port, NULL);

  gst_bin_add_many(GST_BIN(app.pipeline), source, app.convert, resample, capsfilter, app.payloader, sink, NULL);
  if (encoder) gst_bin_add(GST_BIN(app.pipeline), encoder);

  gboolean ok = encoder
      ? gst_element_link_many(app.convert, resample, capsfilter, encoder, app.payloader, sink, NULL)
      : gst_element_link_many(app.convert, resample, capsfilter, app.payloader, sink, NULL);
  if (!ok) { g_printerr("Falha ao ligar o ramo de áudio.\n"); gst_object_unref(app.pipeline); return EXIT_FAILURE; }

  if (dynamic)
    g_signal_connect(source, "pad-added", G_CALLBACK(on_pad_added), &app);
  else if (!gst_element_link(source, app.convert)) {
    g_printerr("Falha ao ligar a fonte.\n"); gst_object_unref(app.pipeline); return EXIT_FAILURE;
  }

  /* ----- Execução ----- */
  app.loop = g_main_loop_new(NULL, FALSE);
  GstBus *bus = gst_element_get_bus(app.pipeline);
  gst_bus_add_watch(bus, bus_call, &app);
#ifdef G_OS_UNIX
  g_unix_signal_add(SIGINT, on_sigint, &app);
#endif

  g_print("[TX] Fonte=%s  Codec=%s  Destino=%s:%d  PT=%d\n", fonte, codec, host, port, pt);
  if (gst_element_set_state(app.pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    g_printerr("[TX] Não foi possível iniciar o pipeline.\n");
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
