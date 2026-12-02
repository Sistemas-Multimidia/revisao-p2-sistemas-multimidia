# Simulado da prova prática

[← Voltar ao índice](../README.md)

Cinco questões no formato anunciado para a P2: uma aplicação em C com GStreamer que **adapta e integra** o que foi feito em aula. Resolva cada uma sem olhar a solução, com no máximo 40 minutos por questão, consultando só o código da aula. Depois compare com [`solucoes/`](solucoes/).

Ponto de partida comum: o transmissor e o receptor de áudio L16 da aula (`transmissor.c` / `receptor.c`, aqui [`04`](../pratica/src/04_audio_rtp_tx.c) e [`05`](../pratica/src/05_audio_rtp_rx.c)) e o vídeo H.264 da Parte 2.

Todas as aplicações recebem os parâmetros pela linha de comando, com valores padrão, e terminam limpo com Ctrl+C (estado `NULL`, `unref` de tudo).

---

## Questão 1: receptor de áudio controlado pelo teclado

Adapte o receptor de áudio RTP da aula (L16, 44,1 kHz, estéreo, *payload* 96) para que o usuário controle o som enquanto ouve.

Requisitos:

1. Argumentos: `[porta=5000] [latencia_ms=200]`.
2. Mantenha o `rtpjitterbuffer` com a latência informada.
3. Comandos lidos do teclado, sem travar o áudio (cada comando seguido de Enter):
   - `+` e `-`: volume ±0,1, limitado a 0,0–2,0;
   - `m`: liga e desliga o mudo;
   - `s`: mostra as estatísticas do jitter buffer (recebidos, perdidos, atrasados);
   - `q`: encerra a aplicação.
4. A cada mudança, imprima o estado, por exemplo `[VOL] 1.20 (mudo: não)`.

Teste com o transmissor da aula (`04_audio_rtp_tx 127.0.0.1 5000 test l16`).

---

## Questão 2: áudio e vídeo na mesma aplicação

Faça um **transmissor** e um **receptor** que enviem e recebam áudio e vídeo ao mesmo tempo.

Transmissor (`q2_av_tx`):

1. Argumentos: `[host=127.0.0.1] [porta_audio=5000]`. O vídeo vai para `porta_audio + 2`.
2. Áudio: tom de teste, codificado em **Opus**, em RTP com *payload* 97.
3. Vídeo: padrão de teste 640×360 a 25 quadros/s com o relógio sobreposto, codificado em **H.264** com baixa latência, em RTP com *payload* 96.
4. As duas cadeias ficam no **mesmo pipeline**.

Receptor (`q2_av_rx`):

1. Argumentos: `[porta_audio=5000] [latencia_ms=200]`.
2. Um jitter buffer para cada fluxo.
3. A cada 2 s, imprima pacotes recebidos e perdidos de cada fluxo: `[STATS] audio pushed=… lost=… | video pushed=… lost=…`.

Pergunta teórica: por que precisamos de duas portas? O que faltaria para garantir sincronia labial?

---

## Questão 3: receptor de vídeo com estatísticas na imagem

Faça um receptor de vídeo H.264 em RTP (compatível com o `06_video_rtp_tx`) que escreva **sobre o próprio vídeo** a qualidade da recepção.

Requisitos:

1. Argumentos: `[porta=5004] [latencia_ms=200]`.
2. A cada 1 s, atualize um texto no canto superior esquerdo do vídeo com:
   - pacotes por segundo;
   - pacotes perdidos no total e em porcentagem;
   - jitter médio em ms;
   - quadros por segundo exibidos.
3. Imprima o mesmo texto no terminal, começando com `[OSD]`.

Teste também com perda simulada (sem root, com `identity drop-probability=0.05` antes do `udpsink`) e confira se a porcentagem aparece.

---

## Questão 4: transmissor de vídeo controlado pelo teclado

Adapte o transmissor de vídeo H.264 em RTP para que o usuário mude a transmissão sem reiniciar o pipeline.

Requisitos:

1. Argumentos: `[host=127.0.0.1] [porta=5004] [bitrate_kbps=800]`.
2. Comandos do teclado (com Enter):
   - `p`: passa para o próximo padrão do `videotestsrc` (`ball`, `smpte`, `snow`, `pinwheel`, voltando ao início);
   - `+` e `-`: taxa de bits do codificador ±200 kbit/s, limitada a 100–5000;
   - `c`: alterna entre colorido e preto e branco;
   - `q`: encerra.
3. A cada 2 s, imprima a taxa **medida** na saída do *payloader* (kbit/s), para comparar com a configurada.

Teste com o receptor `07_video_rtp_rx`.

---

## Questão 5: receptor que toca e grava

Faça um receptor de áudio Opus em RTP que toque o áudio e, **ao mesmo tempo**, grave o que chega num arquivo.

Requisitos:

1. Argumentos: `[porta=5002] [saida=gravacao.ogg] [duracao_s=0]`. Com `duracao_s=0`, grava até o Ctrl+C.
2. Use `tee` para dividir o fluxo em reprodução e gravação.
3. A gravação **não pode recodificar** o áudio: guarde o Opus recebido num contêiner Ogg.
4. Ao terminar (Ctrl+C ou fim do tempo), o arquivo tem que abrir num player. Imprima `arquivo finalizado` quando estiver pronto.

Teste com `04_audio_rtp_tx 127.0.0.1 5002 test opus` e confira o arquivo com `gst-discoverer-1.0 gravacao.ogg`.

---

## Critérios usados na correção das soluções

- Compila sem avisos e roda com os parâmetros padrão.
- As caps do `udpsrc` combinam com o transmissor.
- Erros do bus são mostrados; elementos ausentes são detectados.
- O pipeline vai para `NULL` e é liberado no fim.
- O requisito pedido funciona e pode ser demonstrado pelo terminal.
