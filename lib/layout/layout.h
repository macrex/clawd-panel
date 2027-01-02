#pragma once
#include <vector>

// Geometria do FLUSH DE PREFIXO.
//
// Este painel ignora a janela de escrita: medido, quatro tarjas mandadas para
// linhas diferentes (40, 130, 235 e 355) cairam TODAS na linha 0, e so a ultima
// ficou visivel. A consequencia util e que escrever as N PRIMEIRAS linhas esta
// sempre certo — e ali que elas pertencem.
//
// Na rotacao 1 do Arduino_Canvas, linha do painel = coluna X da paisagem:
//
//     fb[lx * 320 + (319 - ly)]  ==  fb[panel_y * 320 + panel_x]
//     ->  panel_y = lx        panel_x = 319 - ly
//
// Entao "as N primeiras linhas do painel" sao "as N colunas mais a esquerda da
// tela", e SO o que estiver nessa faixa pode ser atualizado barato. Se o selo
// do rodape mudar de canto, a tecnica morre junto.
//
// Sem Arduino de proposito: assim a conta roda nos testes nativos.

// Quantas colunas da esquerda precisam ser enviadas para cobrir o retangulo
// [x, x+w) mais uma margem. Devolve 0 quando nao ha o que enviar.
//
// Passar da largura da tela nao e erro: vira a tela inteira.
int prefixColumns(int x, int w, int margin, int screenW);

// ---- Fileira de caixas de largura FIXA ----
// O rodape mostra tres bichos lado a lado, e cada um pode trocar de animacao
// sem aviso. Se a posicao de cada um saisse da largura do desenho CORRENTE, uma
// troca de estado empurraria os vizinhos pela tela — o selo do meio andaria
// sozinho quando o da esquerda trocasse de sleeping para typing.
//
// Por isso a largura do slot e a MAIOR entre as caras que ele pode mostrar, e o
// desenho fica centrado dentro dela. Slots de largura zero (animacao que faltou
// no cartao) somem da fileira inteira, sem deixar buraco nem vao.

// Largura total da fileira, com os vaos entre os slots que existem.
int rowWidth(const int *widths, int count, int gap);

// Onde comeca o slot `index`, contando de `x0`.
int rowSlotX(const int *widths, int count, int gap, int index, int x0);

// ---- Fileira de fatias IGUAIS ----
// A fileira acima distribui por LARGURA DE SLOT com um vao fixo entre eles, e o
// resultado nao e uniforme aos olhos: cada slot mede o maior sprite que ele pode
// mostrar, o desenho fica centrado dentro dele, e o espaco visual entre dois
// bichos vira "vao + sobra da esquerda + sobra da direita". Medido na placa com
// a turma do South Park: 47, 45 e 27 px entre os quatro. O ultimo colava no
// penultimo e sobrava faixa vazia na direita.
//
// Aqui a faixa inteira e dividida em `count` partes iguais e cada desenho e
// centrado na SUA parte. Os centros ficam equidistantes por construcao, seja
// qual for a largura de cada bicho.
//
// A conta e `index * faixaW / count`, e nao `index * (faixaW / count)`: com a
// divisao por ultimo o resto se distribui entre as fatias, e a soma das larguras
// fecha exatamente `faixaW` — sem isso a fileira encolhe alguns pixels e deixa
// de encostar na margem direita, que e metade do defeito que ela veio corrigir.

// Onde comeca a fatia `index` de uma faixa de `faixaW` dividida em `count`.
int evenSlotX(int faixaW, int count, int index, int x0);

// A largura da fatia `index`. As fatias diferem em no maximo 1 px entre si.
int evenSlotW(int faixaW, int count, int index);

// Onde comeca um desenho de largura `w` centrado num slot que comeca em `slotX`
// e mede `slotW`. Desenho maior que o slot fica alinhado a esquerda em vez de
// escapar para dentro do vizinho anterior.
int centerIn(int slotX, int slotW, int w);

// ---- Barra EMPILHADA ----
// A barra POR MODELO da pagina HOJE: uma fatia por custo, somando exatamente
// `largura`. Cada fatia viva ganha `minW` px antes da reparticao — o Sonnet de
// US$ 0,43 num dia de US$ 97 mediria 2 px e sumiria entre as frestas — e o
// resto vai pelo custo, arredondado para baixo; a ultima fatia viva fecha a
// conta, entao nunca fica abaixo do minimo.
//
// Custo <= 0 (ou sem preco) sai com largura 0: nao ha o que desenhar. Sem
// largura para os minimos, todas saem 0.
void fatiasDaBarra(const float *custos, int n, int largura, int minW, int *out);

// ---- As linhas da FILA, na primeira tela deitada ----
// A geometria mora AQUI, e a UI desenha com ela: quem desenha e quem responde
// ao dedo leem os mesmos numeros, e a conta do dedo tem teste.
const int FILA_Y0    = 118;   // topo da primeira linha
const int FILA_ALT   = 34;
const int FILA_PASSO = FILA_ALT + 3;
const int FILA_MAX   = 4;     // linhas visiveis; as outras viram "+N"

// Qual linha VISUAL esta em `y`, ou -1. O vao de 3 px entre linhas nao e de
// ninguem.
int linhaFilaAt(int y, int quantos);

// ---- Quebra de linha ----
// Quantos caracteres cabem na PRIMEIRA linha de `txt` numa caixa de `cols`
// caracteres, quebrando no ultimo espaco que ainda cabe. Devolve o tamanho
// inteiro quando o texto cabe de uma vez.
//
// Existe por causa da data do reset: "01/08/2026 (Sabado)" mede 19 caracteres e
// o card comporta 15 na fonte grande. Ou quebra, ou volta a ser a letra miuda
// que motivou o aumento.
//
// Sem espaco aproveitavel a palavra e cortada seco em `cols`: uma linha cortada
// e ruim, escrever para fora do card e pior.
int breakAt(const char *txt, int cols);

// ---- Os alvos de toque da tela EM PE ----
//
// Um alvo errado nao da erro: ele so nao responde, ou responde no lugar do
// vizinho. E quando o painel esta na parede, a unica forma de descobrir e
// tocando — que e exatamente o que nao da para fazer quando o cartao trava e a
// placa nao sobe.
//
// Por isso os retangulos moram aqui, longe do canvas: assim eles sao conferidos
// no PC, contra as posicoes MEDIDAS numa foto da tela real (ver
// test/test_alvos). O `ui.cpp` continua dono do desenho e da pergunta "estamos
// em pe?"; o que saiu foi so a aritmetica dos cantos.
struct Alvo {
    int x = 0, y = 0, w = 0, h = 0;
};

bool dentro(const Alvo &a, int x, int y);

// O bicho do cabecalho, que gira a tela. Canto superior esquerdo, e o alvo mais
// forte de todos (ver lib/gesture/acao.h) porque em pe ele e a unica saida.
//
// 76x46 e nao o tamanho do desenho: o bicho muda de LARGURA conforme o nivel e o
// sorteio do rodizio. Medidos na placa: 33x32, 51x30, 64x35 — um alvo do tamanho
// do desenho encolheria junto com ele, e acertar 33 px de largura com o dedo num
// painel de parede nao acontece. Se um sorteio trouxer um bicho mais largo que
// 76, o excesso simplesmente nao gira, e o dedo continua tendo alvo de sobra.
Alvo alvoIconeCabecalho();

// ---- Os tres atalhos de ensaio ----
// Os limites deixaram de ser duas faixas EMPILHADAS e viraram duas COLUNAS lado
// a lado de 143x98. Os alvos seguiram: a regra continua "percentual a direita,
// rotulo a esquerda", so que agora dentro da coluna de cada janela, e nao dentro
// da largura do painel.
//
// A METADE ESQUERDA das duas colunas fica livre de proposito: nenhum dos dois
// rotulos abre nada, e um alvo sem acao ali roubaria o toque de quem erra a
// mira no percentual ao lado. O da semana ja teve dono — ensaiava a morte do
// Kenny — e voltou a ser espaco morto quando aquele estado saiu do painel.

// O percentual da janela de 5h: metade DIREITA da coluna da esquerda. Duplo
// toque ali ensaia a tela de reset.
Alvo alvoPctSessao();

// O percentual da janela de 7 dias: metade DIREITA da coluna da direita. Duplo
// toque ali abre a tela do Token sem esperar o limite estourar.
Alvo alvoPctSemana();

// ---- Os dois alvos da primeira tela DEITADA ----
// Deitado nao ha coluna de limite: cada janela e um ANEL de 136 px de diametro,
// com o rotulo ("SESSAO", "SEMANA") escrito no miolo dele. O alvo e o anel
// INTEIRO e nao a palavra — 36x8 px nao e alvo de dedo, e o miolo do anel nao
// pertence a mais nada.
//
// Eles ficam mais alto que os alvos em pe (y 50..186 contra 114..212), e essa e
// a unica razao de existirem separados: a geometria deitada nao e a mesma tela
// mais larga, e um alvo herdado apontaria para o vazio entre o anel e a lista.
Alvo alvoAnelSessaoDeitado();
Alvo alvoAnelSemanaDeitado();

// ---- Em que escala um desenho cabe numa caixa ----
// A escala e uma RAZAO e nao um divisor inteiro, e a diferenca e o tamanho do
// bicho na tela: o Token mede 224x336 e a faixa deitada tem 240x250. Por
// divisor inteiro so havia 336 (nao cabe) e 168 — metade da tela util jogada
// fora. Por razao ele entra em 167x250, que e o que a caixa comporta.
//
// A razao e devolvida sem simplificar: quem desenha so faz `v * num / den`, e
// reduzir a fracao nao mudaria um pixel do resultado.
//
// Ela AMPLIA quando o desenho e menor que a caixa (o Clawd dormindo tem 192x169
// e sobra espaco), e e por isso que a caixa e o parametro, e nao um teto: um
// bicho que so encolhe deixa metade da faixa vazia quando ele e o pequeno.
struct Escala {
    int num = 1, den = 1;
};

// Entrada degenerada (qualquer lado <= 0) devolve 1:1 — desenhar em tamanho
// nativo e melhor do que multiplicar por uma escala que ninguem calculou.
Escala escalaParaCaber(int w, int h, int caixaW, int caixaH);

// ---- A grade de botoes da pergunta ----
// Deitada, a tela de pergunta tem 158 px de miolo contra 292 em pe. Com quatro
// opcoes o botao fica em 33 px — dois pixels abaixo do limiar que libera o
// corpo 2 — e o rotulo cai para a grade de 8 px. O que sobra deitado e LARGURA:
// 440 px para um rotulo que enche metade da linha.
//
// A grade troca largura por altura: quatro opcoes deitadas viram duas colunas
// de 216x75 em vez de quatro faixas de 33, sem tirar a fileira de bichos do
// rodape. O preco esta no texto, que passa a ter metade das colunas — e por
// isso a segunda coluna so aparece deitada e a partir de QUATRO opcoes. Com
// tres ou menos a faixa inteira ainda da altura de sobra, e reparti-la so
// encolheria o rotulo em troca de nada.

// Quantas colunas a grade usa. Em pe e sempre uma: la a altura e o que sobra.
int gradeColunas(int total, bool deitado);

// A area util da grade e o teto de cada celula.
struct Grade {
    int x = 0, larg = 0;      // faixa horizontal
    int topo = 0, fim = 0;    // faixa vertical
    int gap = 0;              // vao entre celulas, nas duas direcoes
    int altMin = 0;           // celula mais baixa que isto nao vale desenhar
    int cols = 1;
};

// A celula `i` de `total`, ou false quando ela nao cabe — ou quando o indice
// esta fora da contagem.
//
// A ULTIMA celula de uma contagem impar ocupa a largura inteira: numa grade de
// duas colunas com cinco opcoes ela ficaria sozinha na fileira de baixo, com
// metade da tela vazia ao lado, e o rotulo dela pagaria por um espaco que
// ninguem esta usando.
bool gradeCelula(const Grade &g, int i, int total, Alvo &out);

// ---- As ruas dos agentes ----
// A area das sessoes nas duas orientacoes: ruas a noite, com um lote por agente, e
// todos os lotes do mesmo tamanho. Deitado e uma rua so. Em pe sao ate duas ruas de
// dois lotes, com o bicho em dobro; de cinco agentes para cima, tres ruas mais
// baixas. Quem desenha e quem responde ao dedo leem esta mesma conta.
const int LOTES_MAX = 12;    // passou disso, o ultimo lote diz "+N"
// Abaixo do chao: a barra do contexto, a placa do nome e, no lote largo, as etiquetas;
// no estreito, onde nada cabe ao lado do poste, o tempo em corpo 2.
inline bool loteLargo(int w) { return w >= 90; }
inline int  peDoLote(int w)  { return loteLargo(w) ? 32 : 35; }

struct RuasGeo {
    std::vector<Alvo> ruas, lotes;
    int esc = 1;             // o tamanho do bicho
};
RuasGeo ruasDosAgentes(int n, bool emPe);

// ---- A borda de quem roda ----
// O contorno de um retangulo de canto redondo, pixel a pixel: e o caminho da luz que da a
// volta no lote.

// Quantos pixels o canto come na linha `i` de um lado de `n` (>= 10) pixels.
int recuoDaBorda(int i, int n);

// O tamanho do contorno e o `k`-esimo ponto dele (0 <= k < perimetro), no sentido
// do relogio a partir do canto de cima a esquerda.
int  perimetro(int w, int h);
void pontoDaBorda(int k, int w, int h, int &i, int &j);

// ---- Os temas que desenham a primeira tela do zero (ver ajustes::telaPropria) ----
// Sem a turma e sem a rua, cada agente tem um lugar largo: uma fila deitado, ate duas em
// pe. Quem desenha e quem responde ao dedo leem esta mesma conta.
const int LUGARES_MAX = 8;       // passou disso, o ultimo lugar diz "+N"
std::vector<Alvo> lugaresDosAgentes(int n, bool emPe);

// O anel da sessao (0) e o da semana (1) em pe, com o prazo embaixo. Deitado eles ficam
// onde os da tela de sempre estao.
Alvo alvoAnelProprio(int qual);
