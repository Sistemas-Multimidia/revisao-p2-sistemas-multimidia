/*
 * 01_parse_launch.c — O jeito mais rápido: pipeline a partir de texto (mesma sintaxe do gst-launch-1.0)
 *
 * Útil para testar uma ideia na prova antes de escrever elemento por elemento.
 * gst_bin_get_by_name() recupera elementos com "name=" para mudar propriedades depois.
 *
 * Uso: ./01_parse_launch ["descrição do pipeline"]
 *   ./01_parse_launch
 *   ./01_parse_launch "videotestsrc pattern=snow ! videoconvert ! autovideosink"
 *   ./01_parse_launch "audiotestsrc wave=sine freq=880 ! volume name=vol volume=0.3 ! audioconvert ! autoaudiosink"
 */
#include <gst/gst.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
  gst_init(&argc, &argv);

  const gchar *desc = argc > 1 ? argv[1]
      : "videotestsrc pattern=ball is-live=true ! video/x-raw,width=640,height=480,framerate=30/1 "
        "! timeoverlay name=relogio ! videoconvert ! autovideosink";

  GError *err = NULL;
  GstElement *pipeline = gst_parse_launch(desc, &err);
  if (!pipeline) {
    g_printerr("Erro no pipeline: %s\n", err->message);
    g_clear_error(&err);
    return EXIT_FAILURE;
  }
  if (err) {                         /* pipeline criado, mas com aviso (ex.: link parcial) */
    g_printerr("Aviso: %s\n", err->message);
    g_clear_error(&err);
  }

  /* Exemplo de acesso a um elemento nomeado */
  GstElement *relogio = gst_bin_get_by_name(GST_BIN(pipeline), "relogio");
  if (relogio) {
    g_object_set(relogio, "font-desc", "Sans 24", NULL);
    gst_object_unref(relogio);
  }

  g_print("Pipeline: %s\n", desc);
  gst_element_set_state(pipeline, GST_STATE_PLAYING);

  /* Sem GMainLoop: espera bloqueando até ERRO ou EOS (feche a janela ou Ctrl+C) */
  GstBus *bus = gst_element_get_bus(pipeline);
  GstMessage *msg = gst_bus_timed_pop_filtered(bus, GST_CLOCK_TIME_NONE,
                                               GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
  if (msg && GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    g_printerr("Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
    g_clear_error(&err);
    g_free(dbg);
  } else {
    g_print("EOS\n");
  }
  if (msg) gst_message_unref(msg);

  gst_object_unref(bus);
  gst_element_set_state(pipeline, GST_STATE_NULL);
  gst_object_unref(pipeline);
  return EXIT_SUCCESS;
}
