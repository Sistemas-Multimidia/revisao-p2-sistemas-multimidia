/*
 * 11_gtk4_receptor.c — Receptor RTP H.264 com interface GTK4 (vídeo dentro da janela)
 *
 *   udpsrc -> rtpjitterbuffer -> rtph264depay -> h264parse -> decoder -> videoconvert -> gtk4paintablesink
 *                                                                                          │
 *                                                       GtkPicture <── propriedade "paintable"
 *
 * Interface: porta, latência do jitter buffer, Iniciar/Parar, status e estatísticas ao vivo.
 * Mesma ideia do branch feature/interface-grafica da aula (lá em C++), aqui em C puro.
 *
 * GTK e GStreamer compartilham o main loop padrão do GLib: o bus watch e os timers
 * rodam na thread da interface, então dá para mexer em widgets dentro deles.
 * Se gtk4paintablesink não existir (pacote gstreamer1-plugin-gtk4 / gst-plugin-gtk4),
 * cai para autovideosink, que abre uma janela separada.
 *
 * Uso: ./11_gtk4_receptor [porta=5004] [auto]   (transmissor: ./06_video_rtp_tx 127.0.0.1 5004)
 *   "auto" inicia a recepção ao abrir a janela.
 */
#include <gst/gst.h>
#include <gtk/gtk.h>
#include <stdlib.h>

#if !GLIB_CHECK_VERSION(2, 74, 0)          /* Ubuntu 22.04 e anteriores */
#define G_APPLICATION_DEFAULT_FLAGS G_APPLICATION_FLAGS_NONE
#endif

typedef struct {
  GtkWidget  *picture;
  GtkWidget  *spin_porta;
  GtkWidget  *spin_latencia;
  GtkWidget  *botao;
  GtkWidget  *status;
  GstElement *pipeline;
  GstElement *jitter;
  guint       bus_watch;
  guint       timer;
  gint        porta_inicial;
  gboolean    auto_iniciar;
} App;

static void parar(App *app);

static gboolean bus_call(GstBus *bus, GstMessage *msg, gpointer user_data) {
  App *app = user_data;
  switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
      GError *err = NULL; gchar *dbg = NULL;
      gst_message_parse_error(msg, &err, &dbg);
      gchar *txt = g_strdup_printf("Erro: %s", err->message);
      g_printerr("%s\n", txt);
      parar(app);
      gtk_label_set_text(GTK_LABEL(app->status), txt);
      g_free(txt);
      g_clear_error(&err); g_free(dbg);
      break;
    }
    case GST_MESSAGE_ELEMENT: {
      const GstStructure *s = gst_message_get_structure(msg);
      if (s && gst_structure_has_name(s, "GstUDPSrcTimeout"))
        gtk_label_set_text(GTK_LABEL(app->status), "Aguardando pacotes (nada há 3 s)...");
      break;
    }
    default: break;
  }
  return G_SOURCE_CONTINUE;
}

static gboolean atualizar_stats(gpointer user_data) {
  App *app = user_data;
  if (!app->jitter) return G_SOURCE_CONTINUE;
  GstStructure *st = NULL;
  g_object_get(app->jitter, "stats", &st, NULL);
  guint64 pushed = 0, lost = 0, late = 0;
  if (st) {
    gst_structure_get_uint64(st, "num-pushed", &pushed);
    gst_structure_get_uint64(st, "num-lost", &lost);
    gst_structure_get_uint64(st, "num-late", &late);
    gst_structure_free(st);
  }
  gdouble perda = (pushed + lost) ? 100.0 * lost / (pushed + lost) : 0.0;
  gchar *txt = g_strdup_printf("Recebendo | pacotes=%" G_GUINT64_FORMAT "  perdidos=%" G_GUINT64_FORMAT
                               "  atrasados=%" G_GUINT64_FORMAT "  perda=%.1f%%", pushed, lost, late, perda);
  gtk_label_set_text(GTK_LABEL(app->status), txt);
  g_print("[GUI] %s\n", txt);
  g_free(txt);
  return G_SOURCE_CONTINUE;
}

static void parar(App *app) {
  if (app->timer) { g_source_remove(app->timer); app->timer = 0; }
  if (app->pipeline) {
    gst_element_set_state(app->pipeline, GST_STATE_NULL);
    if (app->bus_watch) { g_source_remove(app->bus_watch); app->bus_watch = 0; }
    gst_object_unref(app->pipeline);
    app->pipeline = NULL;
    app->jitter = NULL;
  }
  gtk_picture_set_paintable(GTK_PICTURE(app->picture), NULL);
  gtk_button_set_label(GTK_BUTTON(app->botao), "Iniciar");
  gtk_widget_set_sensitive(app->spin_porta, TRUE);
  gtk_widget_set_sensitive(app->spin_latencia, TRUE);
  gtk_label_set_text(GTK_LABEL(app->status), "Parado");
}

static gboolean iniciar(App *app) {
  gint porta    = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->spin_porta));
  guint latencia = (guint) gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->spin_latencia));

  GstElement *pipeline = gst_pipeline_new("gtk-rx");
  GstElement *src    = gst_element_factory_make("udpsrc",          "rede");
  GstElement *jitter = gst_element_factory_make("rtpjitterbuffer", "jitter");
  GstElement *depay  = gst_element_factory_make("rtph264depay",    "depay");
  GstElement *parse  = gst_element_factory_make("h264parse",       "parse");
  GstElement *dec    = gst_element_factory_make("avdec_h264",      "decoder");
  if (!dec) dec      = gst_element_factory_make("openh264dec",     "decoder");
  GstElement *conv   = gst_element_factory_make("videoconvert",    "conv");
  GstElement *sink   = gst_element_factory_make("gtk4paintablesink", "tela");
  gboolean embutido  = sink != NULL;
  if (!sink) sink    = gst_element_factory_make("autovideosink",   "tela");

  if (!pipeline || !src || !jitter || !depay || !parse || !dec || !conv || !sink) {
    gtk_label_set_text(GTK_LABEL(app->status), "Elemento GStreamer ausente (veja o terminal).");
    if (pipeline) gst_object_unref(pipeline);
    return FALSE;
  }

  GstCaps *caps = gst_caps_from_string(
      "application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,payload=96");
  g_object_set(src, "port", porta, "caps", caps, "timeout", (guint64) 3 * GST_SECOND, NULL);
  gst_caps_unref(caps);
  g_object_set(jitter, "latency", latencia, "do-lost", TRUE, NULL);

  gst_bin_add_many(GST_BIN(pipeline), src, jitter, depay, parse, dec, conv, sink, NULL);
  if (!gst_element_link_many(src, jitter, depay, parse, dec, conv, sink, NULL)) {
    gtk_label_set_text(GTK_LABEL(app->status), "Falha ao ligar o pipeline.");
    gst_object_unref(pipeline);
    return FALSE;
  }

  if (embutido) {
    GdkPaintable *paintable = NULL;
    g_object_get(sink, "paintable", &paintable, NULL);     /* o sink desenha neste paintable */
    gtk_picture_set_paintable(GTK_PICTURE(app->picture), paintable);
    g_object_unref(paintable);
  }

  GstBus *bus = gst_element_get_bus(pipeline);
  app->bus_watch = gst_bus_add_watch(bus, bus_call, app);
  gst_object_unref(bus);

  app->pipeline = pipeline;
  app->jitter = jitter;
  if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    parar(app);
    gtk_label_set_text(GTK_LABEL(app->status), "Não foi possível iniciar (porta em uso?).");
    return FALSE;
  }
  app->timer = g_timeout_add_seconds(1, atualizar_stats, app);

  gtk_button_set_label(GTK_BUTTON(app->botao), "Parar");
  gtk_widget_set_sensitive(app->spin_porta, FALSE);
  gtk_widget_set_sensitive(app->spin_latencia, FALSE);
  gchar *txt = g_strdup_printf("Escutando porta %d (latência %u ms)%s", porta, latencia,
                               embutido ? "" : " — vídeo em janela separada");
  gtk_label_set_text(GTK_LABEL(app->status), txt);
  g_free(txt);
  return TRUE;
}

static void on_botao(GtkButton *button, gpointer user_data) {
  App *app = user_data;
  if (app->pipeline) parar(app);
  else iniciar(app);
}

static gboolean on_close(GtkWindow *window, gpointer user_data) {
  App *app = user_data;
  if (app->pipeline) parar(app);
  return FALSE;                                   /* deixa a janela fechar */
}

static void activate(GtkApplication *gapp, gpointer user_data) {
  App *app = user_data;
  GtkWidget *window = gtk_application_window_new(gapp);
  gtk_window_set_title(GTK_WINDOW(window), "Receptor RTP H.264 — GTK4 + GStreamer");
  gtk_window_set_default_size(GTK_WINDOW(window), 800, 560);

  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(vbox, 8);
  gtk_widget_set_margin_end(vbox, 8);
  gtk_widget_set_margin_top(vbox, 8);
  gtk_widget_set_margin_bottom(vbox, 8);

  GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  app->spin_porta = gtk_spin_button_new_with_range(1024, 65535, 1);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->spin_porta), app->porta_inicial);
  app->spin_latencia = gtk_spin_button_new_with_range(0, 5000, 10);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->spin_latencia), 200);
  app->botao = gtk_button_new_with_label("Iniciar");
  g_signal_connect(app->botao, "clicked", G_CALLBACK(on_botao), app);

  gtk_box_append(GTK_BOX(hbox), gtk_label_new("Porta:"));
  gtk_box_append(GTK_BOX(hbox), app->spin_porta);
  gtk_box_append(GTK_BOX(hbox), gtk_label_new("Jitter buffer (ms):"));
  gtk_box_append(GTK_BOX(hbox), app->spin_latencia);
  gtk_box_append(GTK_BOX(hbox), app->botao);

  app->picture = gtk_picture_new();
  gtk_widget_set_vexpand(app->picture, TRUE);
  gtk_widget_set_hexpand(app->picture, TRUE);

  app->status = gtk_label_new("Parado");
  gtk_label_set_xalign(GTK_LABEL(app->status), 0.0f);

  gtk_box_append(GTK_BOX(vbox), hbox);
  gtk_box_append(GTK_BOX(vbox), app->picture);
  gtk_box_append(GTK_BOX(vbox), app->status);
  gtk_window_set_child(GTK_WINDOW(window), vbox);

  g_signal_connect(window, "close-request", G_CALLBACK(on_close), app);
  gtk_window_present(GTK_WINDOW(window));
  if (app->auto_iniciar) iniciar(app);
}

int main(int argc, char *argv[]) {
  App app = {0};
  gst_init(&argc, &argv);
  app.porta_inicial = argc > 1 ? atoi(argv[1]) : 5004;
  app.auto_iniciar  = argc > 2 && g_strcmp0(argv[2], "auto") == 0;

  GtkApplication *gapp = gtk_application_new("edu.cmp1103.receptor", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(gapp, "activate", G_CALLBACK(activate), &app);
  /* argv não é repassado: os argumentos já foram lidos acima */
  int status = g_application_run(G_APPLICATION(gapp), 0, NULL);
  g_object_unref(gapp);
  return status;
}
