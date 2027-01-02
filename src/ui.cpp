#include "ui.h"
#include <math.h>
#include "term_parse.h"
#include "cp437.h"
#include "display.h"
#include "board_pins.h"
#include "view_model.h"
#include "clawd.h"
#include "layout.h"
#include "grupos.h"
#include "previsao.h"
#include "relogio.h"
#include "provedores.h"
#include "ajustes.h"
#include "DejaVuSans7pt7b.h"
#include "hora.h"
#include "semanas.h"
#include "acao.h"      // paginaDeBicho: a mesma regra do laco
#include <algorithm>
#include <cstdio>
#include <cstring>

// As duas telas de bicho DEITADAS sao definidas junto do resto da paisagem (elas
// usam as constantes L_* e o cabecalho deitado, que nascem no fim do arquivo),
// mas quem escolhe entre elas e o molde em pe, que vem antes. Dai a declaracao
// aqui em cima — e em `ui`, que e onde a paisagem inteira mora.
namespace ui {
// A caixa disponivel para o bicho deitado. Quem chama mede o sprite contra ela
// e escolhe a escala (ver escalaParaCaber), porque so o chamador sabe de que
// bicho se trata.
void caixaBichoDeitado(int &larg, int &alt);
void drawTelaBichoDeitado(Arduino_Canvas *g, const Status &s, int staleSeconds,
                          int larg, int alt, int num, int den,
                          bool (*desenhar)(Arduino_Canvas *, int, int, int, int),
                          const char *frase, const char *sub);
// Onde o nome do cabecalho deitado termina — o nome e desenhado pelo codigo em
// pe (drawNomeCabecalho), e a conta usa as constantes da paisagem.
int limiteDoNomeDeitado(const Status &s);
}

namespace {

const uint16_t BG      = RGB565(12, 14, 18);
const uint16_t CARD    = RGB565(26, 30, 38);
const uint16_t FG      = RGB565(235, 238, 242);
const uint16_t MUTED   = RGB565(130, 140, 155);
const uint16_t TRACK   = RGB565(48, 54, 66);
// UM degrau acima do CARD, e so um. E o fundo de cada linha da fila (ver
// drawLinhaFila), que e um objeto proprio. Mais claro que
// isto e a linha comeca a competir com o card que a contem; menos, e o degrau
// some na tela e o cartao deixa de existir.
const uint16_t SUBCARD = RGB565(34, 39, 50);
const uint16_t C_GREEN = RGB565(64, 200, 120);
const uint16_t C_YELL  = RGB565(230, 190, 70);
const uint16_t C_RED   = RGB565(235, 85, 85);
// Quanto da cor do NIVEL entra na folga do ritmo, em porcento sobre o trilho —
// ver drawBar. Nao e cor fixa: ela segue o nivel, entao a barra inteira
// continua falando numa cor so.
const int RITMO_FOLGA = 34;

// A fresta de trilho entre o gasto e o excesso. Dois pixels nas duas
// orientacoes: em 8 px de altura ela ja e um quarto da barra, e mais do que
// isso faria a barra parecer partida em duas.
//
// E a UNICA linha vertical que a barra desenha, e ela so existe quando o gasto
// passou do ritmo. Enquanto ele esta dentro, quem marca o ritmo e a ponta
// arredondada da folga.
const int FRESTA_W = 2;

// ---- A paleta do herdr, para o estado das sessoes ----
// Sao as cores do proprio herdr (ui_theme.h do cliente dele), e nao as nossas:
// quem olha a placa e o terminal ao lado ve a MESMA cor para o mesmo estado, e
// nao precisa traduzir duas paletas. Vale so para as bolinhas de estado — as
// barras e os percentuais continuam na paleta do painel, que fala de outra
// coisa (quanto sobrou), e nao de em que pe esta o agente.
const uint16_t H_WORKING = RGB565(201, 162,  74);   // ambar  #c9a24a
const uint16_t H_DONE    = RGB565( 95, 158, 168);   // teal   #5f9ea8
const uint16_t H_IDLE    = RGB565(125, 169, 125);   // verde  #7da97d
const uint16_t H_BLOCKED = RGB565(192,  90,  85);   // vermelho #c05a55

// A ORIGEM PC2, violeta #9a7fd0: a unica familia de matiz ainda livre — nao
// colide com os niveis, com os estados do herdr nem com o laranja da marca.
// Agente local nao ganha marca nenhuma; so o forasteiro se anuncia.
const uint16_t ROXO_PC2 = RGB565(154, 127, 208);

// Quando o dado esta velho, tudo perde a cor. Uma variavel de modulo evita
// arrastar um parametro "stale" por todas as funcoes de desenho.
bool g_stale = false;

// Ha duas fontes configuradas? Sem isso, nenhum chip de maquina e desenhado.
bool g_duasFontes = false;

// Os modos que o laco liga (ver ui::fila, ui::ajustes, ui::noite).
bool g_fila    = false;
bool g_ajustes = false;
bool g_noite   = false;
bool g_temas   = false;      // o menu de temas, aberto de dentro do painel de ajustes
// O que a tela da noite mostrou por ultimo (ver drawNoite). Vazio = a proxima
// chamada desenha de qualquer jeito.
std::string g_noiteVisto;
// POR QUE o dado esta velho, em ate 11 caracteres — quem escolhe o texto e
// lib/metrics/falha.h, a partir do codigo e da duracao da ultima tentativa.
//
// Era um booleano ("o stale e por queda de radio?") e virou o motivo inteiro
// quando ficou claro que "sem contato" cobria tres situacoes com tres acoes
// diferentes: o processo da API morto, a maquina fora, a API respondendo erro.
const char *g_motivo = "SEM CONTATO";

// ---- O realce de turno concluido ----
//
// A linha da sessao que terminou e ninguem viu ainda ganha uma faixa fraca com
// um traco solido na margem. Ele nao pisca, nao esmaece e nao tem relogio: sai
// no instante em que a bolinha vira verde, e nao um segundo antes nem depois.
//
// ISTO JA FOI UM SUBSISTEMA. A primeira versao guardava uma lista de sessoes
// avisadas com o instante de cada uma e apagava o realce em seis degraus ao
// longo de 30 s — detecao de transicao, fila, expiracao, um tick proprio no
// laco principal. Tudo isso morreu numa linha, porque a API ja publica
// exatamente a pergunta que o realce faz: `done` significa "o turno acabou e
// ninguem viu", e vira falso quando alguem ve.
//
// O que sobrou e melhor e nao so menor. Um realce por tempo mente nos dois
// sentidos: some enquanto voce ainda nao viu, e fica aceso depois que voce ja
// viu. Este acompanha o mesmo estado que pinta a bolinha, entao os dois nunca
// podem discordar.
//
// O teal e o mesmo `H_DONE` da bolinha — o realce nao inventa cor nova, so
// amplia a que aquela linha ja tem.
const int AVISO_TRACO_W = 3;
// A intensidade e FIXA: o meio do caminho da versao que esmaecia, que foi onde
// ela ficou boa na placa. Numeros sobre 48 e sobre 6.
const int AVISO_FUNDO_NUM = 4, AVISO_FUNDO_DEN = 48;   // ~8% de teal
const int AVISO_TRACO_NUM = 4, AVISO_TRACO_DEN = 6;    // ~67% de teal

// Interpola duas cores RGB565 componente a componente. `num/den` = 0 devolve
// `a`, 1 devolve `b`.
uint16_t misturar(uint16_t a, uint16_t b, int num, int den) {
    if (den <= 0) return a;
    const int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    const int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    const int r  = ar + (br - ar) * num / den;
    const int g  = ag + (bg - ag) * num / den;
    const int bl = ab + (bb - ab) * num / den;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

// A marca da linha. `y` e o topo da faixa e `h` a altura.
//
// SEM CANTOS PROPRIOS, e isso e o conserto de um erro concreto: a primeira
// versao usava `fillRoundRect` de raio 6 com ~65% de teal, e dentro de um card
// que ja e um retangulo arredondado ela lia como uma segunda moldura mal
// encaixada — alem de tirar contraste do texto branco por cima. Daqui saem as
// duas regras: margem a margem, como linha de tabela, e fraca o bastante para
// nao disputar com o texto.
//
// A faixa diz QUAL linha; o traco e o que ainda se ve de longe, porque 8% de
// teal sobre o card e quase o card.
// `base` e a cor sobre a qual a marca mistura. Por padrao e o CARD, que e o
// fundo de quase toda linha; a fila passa o SUBCARD, porque la a linha
// tem um fundo proprio e misturar contra o CARD deixaria a marca mais ESCURA
// que a linha que ela deveria realcar.
// `raio` maior que zero = a linha e um CARTAO de canto redondo, e o realce tem
// que ter o mesmo canto. Com `fillRect` dentro de um cartao arredondado a marca
// vaza pelos quatro cantos, e o cartao perde a forma justamente no momento em
// que ele quer chamar atencao — que e o oposto do que a marca serve para fazer.
//
// Com raio, o traco de margem tambem sai: naquela coluna mora a faixa de
// estado, que ja e a marca da borda daquele cartao. Ele so existe na forma
// reta, onde nao ha faixa nenhuma.
void drawAvisoLinha(Arduino_Canvas *g, bool marcado,
                    int x, int y, int w, int h, uint16_t base = CARD,
                    int raio = 0) {
    if (!marcado || g_stale) return;
    const uint16_t fundo = misturar(base, H_DONE, AVISO_FUNDO_NUM,
                                    AVISO_FUNDO_DEN);
    if (raio > 0) {
        g->fillRoundRect(x, y, w, h, raio, fundo);
        return;
    }
    g->fillRect(x, y, w, h, fundo);
    g->fillRect(x, y, AVISO_TRACO_W, h,
                misturar(base, H_DONE, AVISO_TRACO_NUM, AVISO_TRACO_DEN));
}

uint16_t colorOf(Level l) {
    if (g_stale)            return MUTED;
    if (l == Level::Red)    return C_RED;
    if (l == Level::Yellow) return C_YELL;
    return C_GREEN;
}

uint16_t fgColor() { return g_stale ? MUTED : FG; }

// ---- Logo do Claude ----
// O mesmo desenho do CLI:
//     ▐▛███▜▌
//    ▝▜█████▛▘
//      ▘▘ ▝▝
// Aqueles sao blocos Unicode (U+2580..U+259F) e as fontes embutidas do
// Arduino_GFX so tem ASCII, entao imprimi-los sairia lixo. Cada bloco e uma
// celula dividida em QUADRANTES (▐ = metade direita, ▛ = tudo menos o inferior
// direito, ▝ = so o superior direito), o que transforma as 3 linhas de texto
// em um bitmap 17x5 desenhado com retangulos — fiel e independente de fonte.
const int      LOGO_W = 17;
const int      LOGO_H = 5;
const uint16_t LARANJA = RGB565(217, 119, 87);   // laranja da marca, #D97757

// A linha de um agente que ACABOU de aparecer. Mesma forma do aviso de turno
// concluido — faixa fraca com o traco na margem —, em LARANJA: a cor ja
// significa "atividade nova" no resto do painel (o logo, o trabalhando).
//
// Vale por alguns segundos e some sozinha. Nao ha o que responder aqui: e so
// para o olho encontrar quem chegou sem ler a lista inteira.
const int NOVO_FUNDO_NUM = 5, NOVO_FUNDO_DEN = 48;
const int NOVO_TRACO_NUM = 4, NOVO_TRACO_DEN = 6;

// `raio` como em drawAvisoLinha: a marca acompanha o canto do cartao.
void drawNovoLinha(Arduino_Canvas *g, bool novo, int x, int y, int w, int h,
                   uint16_t base = CARD, int raio = 0) {
    if (!novo || g_stale) return;
    const uint16_t fundo = misturar(base, LARANJA, NOVO_FUNDO_NUM,
                                    NOVO_FUNDO_DEN);
    if (raio > 0) {
        g->fillRoundRect(x, y, w, h, raio, fundo);
        return;
    }
    g->fillRect(x, y, w, h, fundo);
    g->fillRect(x, y, AVISO_TRACO_W, h,
                misturar(base, LARANJA, NOVO_TRACO_NUM, NOVO_TRACO_DEN));
}

const char *LOGO[LOGO_H] = {
    "00011111111111100",
    "00011011111101100",
    "01111111111111111",
    "00011111111111100",
    "00001010000101000",
};

// Cada quadrante e desenhado com o DOBRO da altura da largura. No terminal uma
// celula de caractere e ~1:2, entao seus quadrantes tambem sao 1:2 — desenhar
// quadrados deixa o logo 2x mais largo do que deveria (achatado).
// A tag que um agente mostra: a que a maquina dele publicou. Vazia quando ha
// uma fonte so (nao ha o que distinguir) ou contra uma API que nao publica tag.
const std::string &tagDe(const std::string &tag) {
    static const std::string NADA;
    return g_duasFontes ? tag : NADA;
}

// Uma cor por maquina: verde a de casa, violeta a de fora. Duas cores cheias em
// vez de cinza-e-cor porque as duas tags sao dado, e nao legenda — a leitura
// util aqui e "de qual das duas", e nao "esta e a estranha".
uint16_t corDaTag(int origem) { return origem ? ROXO_PC2 : C_GREEN; }

// O selo VIA: o cabecalho desta resposta veio da segunda maquina porque o
// master nao respondeu a volta. Texto escuro sobre violeta para nao competir
// com os numeros — e um aviso de procedencia, nao um alarme.
//
// O nome sai do proprio payload que esta na tela: e a maquina que respondeu
// que diz como se chama.
// A largura do selo, para quem precisa reservar o lugar dele antes de desenhar.
int larguraSeloVia(const std::string &tag) {
    return (tag.empty() ? 11 : (int)tag.size() + 4) * 6 + 10;
}

int drawSeloVia(Arduino_Canvas *g, int x, int y, const std::string &tag) {
    const std::string txt = tag.empty() ? "VIA RESERVA" : "VIA " + tag;
    const int w = larguraSeloVia(tag);
    g->fillRoundRect(x, y, w, 16, 4, ROXO_PC2);
    g->setTextColor(BG);
    g->setTextSize(1);
    g->setCursor(x + 5, y + 4);
    g->print(txt.c_str());
    return w;
}

int logoW(int sx) { return LOGO_W * sx; }
int logoH(int sx) { return LOGO_H * sx * 2; }

void drawLogo(Arduino_Canvas *g, int x, int y, int sx, uint16_t color) {
    const int sy = sx * 2;
    for (int r = 0; r < LOGO_H; r++)
        for (int c = 0; c < LOGO_W; c++)
            if (LOGO[r][c] == '1')
                g->fillRect(x + c * sx, y + r * sy, sx, sy, color);
}

// A turma DEITADA, no canto inferior esquerdo do rodape, limpa e redesenhada. O
// rodape completo (drawFooter) e o quadro de animacao (ui::redrawAnimacao) passam
// os dois por aqui, e por isso ela e a mesma em toda tela deitada.
//
// Tres bichos animados, so o da esquerda falando de estado (ver clawd.h). Todos
// pisam na MESMA linha, e nao centrados: os quadros tem alturas diferentes e
// centrar faria cada um flutuar na sua. O logo antigo carregava a cor da pior
// metrica; essa informacao migrou para o cabecalho, com numero e tudo. Sem o
// cartao, cai no logo de sempre — laranja, ja que o papel de indicador nao e
// mais dele.
//
// Devolve onde a turma termina (x), para o rodape saber ate onde ela vai e o
// quadro de animacao ate onde enviar; zero quando o que ficou foi o logo, que
// nao anima.
int drawTurmaDeitada(Arduino_Canvas *g) {
    const int chao = SCREEN_H - 8;
    const int w = clawd::crewW();
    const int h = clawd::crewH();
    // Limpa a faixa INTEIRA antes de blitar. O blit pula os pixels
    // transparentes, entao sem limpar os quadros se acumulam uns sobre os
    // outros. E a caixa maxima da fileira, e nao a do quadro atual, para que
    // trocar de animacao nao deixe resto da anterior.
    if (w && h) g->fillRect(14, chao - h, w, h, BG);
    if (w && clawd::drawCrewInto(g, 14, chao)) return 14 + w;
    const int fs = 3;
    drawLogo(g, 14, chao - logoH(fs) - 6, fs, g_stale ? MUTED : LARANJA);
    return 0;
}

void drawFooter(Arduino_Canvas *g, const Status &s, int page, int staleSeconds) {
    // Fora das paginas de bicho grande: nelas o caranguejo ja ocupa a tela
    // inteira e o trio seria o mesmo desenho de novo. Na do nivel o rodape
    // ainda e usado — pela barra de XP, que precisa da largura toda.
    //
    // A TELA NOVA TEM a fileira, no mesmo canto inferior esquerdo das outras.
    // Ela saiu do MIOLO — que era onde ela morava em pe, e onde deitado ela
    // custaria caro e roubaria o espaco dos aneis —, nao do painel.
    const int turmaFim = paginaDeBicho(page) ? 0 : drawTurmaDeitada(g);

    // Passo de 16 e nao os 18 de quando eram cinco: as duas bolinhas novas
    // comeriam 36 px da faixa da idade do dado, que ja divide o rodape com a
    // turma. Com 16 o "ha 12s" ainda cabe na linha delas (ver abaixo).
    const int PASSO = 16;
    for (int i = 0; i < ui::paginas(); i++) {
        const int cx = SCREEN_W - 40 - (ui::paginas() - 1 - i) * PASSO;
        if (i == page) g->fillCircle(cx, SCREEN_H - 26, 5, fgColor());
        else           g->drawCircle(cx, SCREEN_H - 26, 5, MUTED);
    }

    // Idade do dado, a esquerda das bolinhas de pagina. Morava no cabecalho e
    // saiu de la para o relogio caber: ali era a informacao menos consultada
    // ocupando o canto mais visivel da tela. Com dado velho ela vira o aviso —
    // mesmo lugar, em amarelo, sem faixa extra.
    //
    // O texto sai de lib/metrics/view_model.h: ele era escrito aqui e outra vez,
    // palavra por palavra, na versao em pe. `false` desliga o ramo do master
    // fora — deitado o rodape divide a largura com a fileira de bichos, e o
    // cabecalho ja mostra o selo VIA.
    std::string txt = textoVetustez(s, staleSeconds, g_motivo, false);

    const int dotEsq = SCREEN_W - 40 - (ui::paginas() - 1) * PASSO - 5;

    // A fileira do rodape cresceu para 219 px quando o alert e o sweeping
    // entraram nela, e vai ate x=233. O texto e alinhado a direita, entao um
    // atraso longo o empurra para ca — "SEM CONTATO HA 3600h" com o prefixo do
    // motor comeca em x=225 e escreveria por cima do primeiro bicho.
    //
    // Encolher o texto, e nao mover a fileira: a fileira precisa comecar em
    // x=14 para caber na faixa do flush de prefixo (ver display::flushPrefix).
    // So o aviso de contato perdido chega a esse tamanho; a idade normal ("12s")
    // nao tem como encostar em nada.
    const int trioFim = turmaFim ? turmaFim : 14;
    if (staleSeconds > 0 && dotEsq - 12 - (int)txt.size() * 6 < trioFim + 8)
        txt = textoVetustezCurto(s, staleSeconds);
    // O AVISO DE CARTAO AUSENTE SAIU DAQUI, e a razao dele e que sumiu.
    //
    // Ele existia porque sem cartao o painel funcionava pela metade: a config
    // vinha da NVS, o Wi-Fi associava e os numeros apareciam, mas todo sprite
    // falhava e a tela ficava com bichos que nao trocam. O aviso dava nome a
    // esse defeito, que antes so a serial sabia.
    //
    // Os sprites agora moram na flash (src/assets.h). Com o cartao fora ou
    // travado em 0x107, o painel desenha COMPLETO — a fileira, o cabecalho, o
    // clima, tudo. Um aviso vermelho permanente para uma condicao que nao
    // degrada mais nada e alarme falso, e alarme falso ensina a ignorar o
    // rodape, que e onde mora o aviso que importa: o contato perdido.
    //
    // O fato continua registrado onde ele ainda serve para diagnosticar: a
    // serial diz no boot se o cartao montou.
    // Amarelo tambem quando o motor e o de reserva: os dois motores nao tem a
    // mesma confiabilidade, e mostrar estado deduzido com a cara de estado lido
    // seria a mesma mentira que o aviso de contato perdido existe para evitar.
    g->setTextColor((staleSeconds > 0 || s.hooksEngine) ? C_YELL : MUTED);
    g->setTextSize(1);
    // COM SETE BOLINHAS NEM O ENCURTADO CABE: entre a turma do South Park
    // (~x=281) e a primeira bolinha sobram ~50 px — a idade normal ("ha 12s",
    // 36) passa, o "S/CONTATO 12s" (78) nao. Na linha das bolinhas ele passaria
    // por cima dos bichos, e o redesenho da turma apagaria a ponta dele a cada
    // quadro. Ele sobe uma linha, alinhado a ponta DIREITA das bolinhas, onde a
    // faixa livre e larga.
    int tx = dotEsq - 12 - (int)txt.size() * 6;
    int ty = SCREEN_H - 30;
    if (tx < trioFim + 8) {
        tx = SCREEN_W - 35 - (int)txt.size() * 6;
        ty = SCREEN_H - 44;
    }
    g->setCursor(tx, ty);
    g->print(txt.c_str());

    // O CARIMBO DOS LIMITES (`textoSincronia`) NAO APARECE AQUI, so no rodape
    // em pe. Deitado a ponta esquerda e da fileira de bichos, entao ele so
    // caberia espremido entre ela e a vetustez — e some justamente quando o
    // aviso de contato perdido cresce, ou seja, na hora em que uma linha some
    // sem explicacao. Um dado que aparece e desaparece conforme o vizinho e
    // pior do que um dado que mora num lugar so.
    //
    // As duas faixas de limite continuam esmaecendo aqui (ver Metric::memoria):
    // o que nao existe deitado e o carimbo, nao o aviso.
}

// As duas janelas de limite, em segundos. Sao elas que transformam o prazo que
// falta no quanto ja passou — a API manda quanto FALTA, e nao quanto correu.
const int JANELA_5H = 5 * 3600;
const int JANELA_7D = 7 * 24 * 3600;

// Quanto da janela ja correu, em porcento, ou -1 quando nao da para saber.
//
// `resetsIn` maior que a janela nao e erro de conta: a API arredonda para cima e
// pode devolver 18010 s numa janela de 18000. Serrar em 0..100 aqui evita que o
// desenho tenha que desconfiar do numero.
int ritmoPct(const Metric &m, int janelaSeg) {
    if (!m.known || janelaSeg <= 0 || m.resetsIn <= 0) return -1;
    const long correu = (long)janelaSeg - m.resetsIn;
    if (correu <= 0) return 0;
    if (correu >= janelaSeg) return 100;
    return (int)(correu * 100 / janelaSeg);
}

// A barra com o RITMO por tras: onde o gasto estaria se ele acompanhasse o
// relogio da janela.
//
// TUDO sai da mesma cor — a do nivel —, so que em intensidades diferentes sobre
// o trilho. A barra e a cor cheia; a folga ate a marca e a mesma cor bem
// apagada; a marca fica entre as duas. Ler tres tons de uma familia so e mais
// facil do que ler tres cores diferentes, e a barra ja muda de cor sozinha:
// uma cor fixa para a folga brigaria com o verde, o amarelo e o vermelho em
// momentos diferentes.
//
// Duas formas, porque as duas situacoes nao merecem o mesmo peso:
//
//   dentro do ritmo -> a folga aparece em tom apagado, e a ponta dela e a
//       marca. E credito que o relogio ja liberou: da para ver, sem gritar.
//   passou do ritmo -> o excesso vira faixa cheia, separada do gasto por uma
//       fresta de trilho. Ai sim ha o que ver, e a area diz de quanto foi sem
//       precisar de numero.
//
// Passar do ritmo nao e erro: quem trabalha em bloco queima 40% da janela de 5h
// na primeira hora. Por isso o excesso pinta so o proprio trecho, sem piscar e
// sem recolorir a barra inteira.
void drawBar(Arduino_Canvas *g, int x, int y, int w, int h, const Metric &m,
             int janelaSeg = 0) {
    g->fillRoundRect(x, y, w, h, h / 2, TRACK);
    if (!m.known) return;

    // Preenchimento menor que a altura nao tem como virar pilula — o
    // fillRoundRect quebra — e sumia. Numa barra de 12 px isso escondia tudo
    // ate 4%, que e exatamente o comeco de janela em que mais se olha para
    // ela. O piso arredonda para cima: 3% aparece como um ponto, e um ponto e
    // informacao.
    auto piso = [&](int v) { return (v > 0 && v < h) ? h : v; };
    const int fw = piso(barWidth(m.pct, w));
    const int rp = ritmoPct(m, janelaSeg);
    const int fr = rp < 0 ? -1 : piso(barWidth(rp, w));
    // LEMBRANCA APAGA A COR DO NIVEL, como o contato perdido ja fazia em
    // `colorOf`. Um numero de uma hora atras com a barra vermelha de sempre
    // grita uma urgencia que ninguem conferiu desde entao; cinza diz a mesma
    // coisa que o resto do bloco: isto vale, mas nao e de agora.
    const uint16_t cor = m.memoria ? MUTED : colorOf(m.level);

    // Sem ritmo conhecido, a barra de sempre e mais nada.
    if (fr < 0) {
        if (fw > 0) g->fillRoundRect(x, y, fw, h, h / 2, cor);
        return;
    }

    if (fw > fr) {
        // PASSOU DO RITMO. O gasto continua na cor do NIVEL — a cor da barra
        // pertence a API (verde/amarelo/vermelho do limite) e nada aqui pode
        // sobrescreve-la. A primeira versao pintava o excesso num vermelho
        // apagado proprio, e a barra ficava vermelha com 3% de uso: alarme de
        // cor para um estado que o nivel dizia ser verde.
        //
        // Quem diz "passou" e so a FRESTA: dois pixels de trilho cravados na
        // posicao do ritmo. O que fica a direita dela e o excesso, legivel
        // pela area, sem cor nova.
        if (fw > 0) g->fillRoundRect(x, y, fw, h, h / 2, cor);

        // Ela termina no ritmo em vez de comecar ali: comecando, comeria o
        // excesso e o ritmo pareceria dois porcento adiante do que e. E vive
        // na parte RETA da barra, porque nos h/2 px de cada ponta o trilho
        // curva e um retangulo ali sairia do desenho.
        const int minX = h / 2;
        const int maxX = w - h / 2 - FRESTA_W;
        if (maxX >= minX) {
            int fx = fr - FRESTA_W;
            if (fx < minX) fx = minX;
            if (fx > maxX) fx = maxX;
            g->fillRect(x + fx, y, FRESTA_W, h, TRACK);
        }
        return;
    }

    // DENTRO DO RITMO. A folga inteira primeiro e o gasto por cima. Nada mais:
    // a PONTA da folga ja e a marca do ritmo, e ela e arredondada como todo
    // resto da barra.
    //
    // Aqui houve um risco vertical, e ele saiu. Uma linha reta encostada numa
    // ponta redonda nao le como marca: le como barra malfeita, e a
    // desproporcao aparecia justamente no caso comum, que e este.
    if (fr > 0) g->fillRoundRect(x, y, fr, h, h / 2, misturar(TRACK, cor, RITMO_FOLGA, 100));
    if (fw > 0) g->fillRoundRect(x, y, fw, h, h / 2, cor);
}

// Escreve em fonte tamanho 2 dentro de `w`, quebrando no ULTIMO espaco que
// ainda cabe. Existe por causa da data: "01/08/2026 (Sabado)" mede 228 px em
// fonte 2 e o card tem 191 uteis, entao ou quebra ou encolhe — e encolher era
// justamente o problema. Sem espaco aproveitavel corta seco, que nunca acontece
// com os dois formatos de hoje mas nao pode virar escrita fora do card.
void printWrapped2(Arduino_Canvas *g, int x, int y, int w, const std::string &txt) {
    const int CH2 = 12;                    // largura do caractere em tamanho 2
    const int cabe = w / CH2;
    if (cabe <= 0 || txt.empty()) return;

    const int corte = breakAt(txt.c_str(), cabe);
    g->setTextSize(2);
    g->setCursor(x, y);
    g->print(txt.substr(0, corte).c_str());
    if (corte >= (int)txt.size()) return;

    // O espaco da quebra nao comeca a segunda linha. Duas linhas e o teto: o
    // card nao tem altura para uma terceira, e nenhum dos dois formatos chega
    // perto disso.
    size_t resto = (size_t)corte;
    if (txt[resto] == ' ') resto++;
    g->setCursor(x, y + 18);
    g->print(txt.substr(resto, cabe).c_str());
}

// Card de metrica com titulo, percentual grande, barra e tempo de reset.
//
// `janelaSeg` e a duracao da janela daquele limite, e so serve para a barra
// saber desenhar o ritmo. Zero desliga o ritmo — e o que vale para qualquer
// metrica que nao seja uma janela com prazo, como o contexto.
void drawCard(Arduino_Canvas *g, int x, int y, int w, int h,
              const char *title, const Metric &m, const char *resetsLabel,
              int janelaSeg = 0) {
    g->fillRoundRect(x, y, w, h, 10, CARD);

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(x + 14, y + 14);
    g->print(title);

    // O TAMANHO SAI DA LARGURA, e nao de uma constante.
    //
    // Com dois cards (219 px, 191 uteis) "100%" em fonte 5 mede 120 e cabe.
    // Com tres (141 px, 113 uteis) nao cabe, e cai para fonte 4, que mede 96.
    // Decidir aqui, e nao em quem chama, e o que faz o painel voltar exatamente
    // a tela antiga quando a API nao manda a quebra por modelo — sem encolher
    // nada a toa.
    // Medido contra "100%" (4 caracteres) e nao contra o valor de agora: pelo
    // texto corrente o card trocaria de fonte ao passar de 99% para 100%, e um
    // numero que muda de tamanho sozinho parece defeito.
    const int util = w - 28;
    const std::string pct = pctText(m);
    const int tamPct = (4 * 6 * 5 <= util) ? 5 : 4;
    // Lembranca sai esmaecida, como todo dado velho aqui. Ver Metric::memoria.
    g->setTextColor(m.known && !m.memoria ? fgColor() : MUTED);
    g->setTextSize(tamPct);
    g->setCursor(x + 14, y + 34);
    g->print(pct.c_str());

    drawBar(g, x + 14, y + 86, w - 28, 12, m, janelaSeg);

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(x + 14, y + 104);
    g->print(resetsLabel);
    // Tamanho 3 contra o 2 do momento absoluto logo abaixo: o prazo e a
    // resposta principal do card e precisa continuar mandando na hierarquia.
    // Com os dois no mesmo tamanho eles empatavam, e o card ficava sem foco.
    // "1d06h" em fonte 3 mede 90 px; o card comporta 191.
    g->setTextColor(m.known && !m.memoria ? fgColor() : MUTED);
    g->setTextSize(3);
    g->setCursor(x + 14, y + 116);
    g->print(m.known && !m.resets.empty() ? m.resets.c_str() : "-");

    // O MESMO instante em relogio ("7:20pm") ou em data ("01/08/2026
    // (Sabado)"). O prazo de cima responde quanto falta; este responde quando —
    // que e a pergunta de quem esta decidindo se ainda comeca mais uma coisa
    // hoje, e que obrigava a fazer a conta de cabeca.
    //
    // Mesmo tamanho do prazo, e nao menor: a primeira versao usou fonte 1 e o
    // dado ficou ilegivel a distancia de onde o painel fica. O card cresceu
    // para caber — havia 60 px vazios abaixo dele, ate a turma do rodape.
    // Apagado, isso sim: e o mesmo dado do numero grande, por outro angulo.
    //
    // Se a API for antiga o campo vem vazio e a linha simplesmente nao existe.
    // Mesma regra de largura. "01/08/2026" sao 10 caracteres, e em fonte 2 eles
    // pedem 120 px — cabe nos 191 de dois cards, nao cabe nos 113 de tres.
    // Abaixo disso a data inteira entra numa linha so em fonte 1 (18 por linha).
    //
    // Este e o elemento que mais perde com os tres cards, e perde de proposito:
    // responde a MESMA pergunta que o prazo logo acima, por outro angulo. O
    // prazo continua em fonte 3 porque e a resposta principal do card.
    if (m.known && !m.at.empty() && m.at != "-") {
        g->setTextColor(MUTED);
        if (util >= 10 * 12) {
            printWrapped2(g, x + 14, y + 146, util, m.at);
        } else {
            g->setTextSize(1);
            g->setCursor(x + 14, y + 146);
            g->print(m.at.c_str());
        }
    }
}

// A bolinha de estado de um agente.
//
// UMA funcao para as duas telas que a desenham — o menu da pagina de contexto e
// o card de sessoes da primeira. O significado da cor e a coisa desta interface
// que menos pode divergir entre dois lugares: duas copias envelheceriam
// diferente e a mesma bolinha passaria a querer dizer coisas distintas conforme
// a pagina.
//
//   BLOQUEADO    vermelho   precisa de voce
//   TRABALHANDO  laranja    esta rodando agora
//   OCIOSO       verde      turno encerrado, nada pendente
//   DESCONHECIDO vazado     sem hooks: nao da para afirmar
//
// Verde aqui NAO e o verde de "contexto abaixo de 50%" — e o mesmo tom, mas
// responde outra pergunta. Como a bolinha so fala de estado, nao ha
// ambiguidade: nesta coluna verde quer dizer "tranquilo".
//
// Antes ela misturava dois eixos: bloqueado e trabalhando falavam de ESTADO, e
// o resto caia na cor do CONTEXTO. Um agente ocioso em 60% ficava amarelo, e
// nada na tela avisava que aquele amarelo tinha mudado de assunto.
//
// Vermelho FIXO e nao pulsante: pulsar custava um redesenho completo a cada
// 140 ms (~45% de CPU) para animar 10 px, porque a bolinha fica fora da faixa
// que o flush de prefixo alcanca. Quem puxa o olho e o selo do rodape, que
// anima o alert por ~9 ms o quadro.
// A cor de um estado, sem desenhar nada. Existe porque a fila passou a
// dizer o estado com uma FAIXA e nao com uma bolinha, e as duas formas nao
// podem divergir de cor — a bolinha da lista e a faixa da fila sao a
// mesma informacao.
uint16_t corDoEstado(AgentState st, bool done) {
    if (g_stale) return MUTED;
    switch (st) {
        case AgentState::Blocked: return H_BLOCKED;
        case AgentState::Working: return H_WORKING;
        case AgentState::Idle:    return done ? H_DONE : H_IDLE;
        default:                  return TRACK;
    }
}

void drawEstadoDot(Arduino_Canvas *g, int cx, int cy, AgentState st, bool done) {
    switch (st) {
        case AgentState::Blocked:
            g->fillCircle(cx, cy, 5, g_stale ? MUTED : H_BLOCKED);
            break;
        case AgentState::Working:
            g->fillCircle(cx, cy, 4, g_stale ? MUTED : H_WORKING);
            break;
        case AgentState::Idle:
            // Teal CHEIO quando o turno terminou e ninguem viu; verde VAZADO
            // quando ja viu. A ordem e a do herdr: `done` e conferido antes de
            // `idle`.
            //
            // A forma tambem e a dele, e nao so a cor: la o ocioso ja visto e um
            // anel, e o preenchimento fica para o que ainda pede atencao. Faz
            // sentido sozinho — cheio pesa mais que vazado, e "ja vi" e o
            // estado que menos precisa puxar o olho desta coluna.
            if (done) g->fillCircle(cx, cy, 4, g_stale ? MUTED : H_DONE);
            else      g->drawCircle(cx, cy, 4, g_stale ? MUTED : H_IDLE);
            break;
        default:
            // Vazado: a forma diz "nao sei" melhor do que mais um tom de cinza
            // cheio, que passaria por ocioso.
            g->drawCircle(cx, cy, 4, TRACK);
            break;
    }
}

// ---- Menu de repos (lateral direita da pagina de contexto) ----
const int MENU_X   = 330;
const int MENU_W   = SCREEN_W - MENU_X - 14;   // 136
const int MENU_Y0  = 54;
const int MENU_ROW = 30;
const int MENU_MAX = 7;                        // cabe entre o cabecalho e o rodape

int menuVisible(int total) { return total < MENU_MAX ? total : MENU_MAX; }

void drawMenu(Arduino_Canvas *g, const Status &s, int selected) {
    const int n = menuVisible((int)s.agents.size());
    for (int i = 0; i < n; i++) {
        const Agent &a = s.agents[i];
        const int y = MENU_Y0 + i * MENU_ROW;

        if (i == selected) g->fillRoundRect(MENU_X, y, MENU_W, MENU_ROW - 4, 6, CARD);

        // Bolinha com a cor daquele agente: da para ver o estado de todos sem
        // precisar selecionar um por um.
        //
        // A bolinha responde UMA pergunta so: em que estado esta este agente.
        //
        //   BLOQUEADO    vermelho pulsante   precisa de voce
        //   TRABALHANDO  laranja da marca    esta rodando agora
        //   OCIOSO       verde               turno encerrado, nada pendente
        //   DESCONHECIDO cinza vazado        sem hooks: nao da para afirmar
        //
        // Verde aqui NAO e o verde de "contexto abaixo de 50%" — e o mesmo tom,
        // mas responde outra pergunta. Como a bolinha agora so fala de estado,
        // nao ha ambiguidade: nesta coluna verde quer dizer "tranquilo".
        //
        // Antes ela misturava dois eixos: bloqueado e trabalhando falavam de
        // ESTADO, e o resto caia na cor do CONTEXTO. Um agente ocioso em 60%
        // ficava amarelo, e nada na tela avisava que aquele amarelo tinha
        // mudado de assunto. O contexto ja aparece em numero grande, em barra e
        // no cabecalho — nao precisava desta bolinha tambem.
        const int cy = y + (MENU_ROW - 4) / 2;
        const int cx = MENU_X + 12;
        drawEstadoDot(g, cx, cy, a.state, a.done);

        g->setTextColor(i == selected ? fgColor() : MUTED);
        g->setTextSize(2);
        g->setCursor(MENU_X + 24, y + 5);
        // 9 caracteres e o que cabe na largura do menu com fonte tamanho 2.
        g->print(a.repo.substr(0, 9).c_str());
    }

    // Nao esconde silenciosamente: diz quantos ficaram de fora.
    const int total = (int)s.agents.size();
    if (total > n) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(MENU_X + 24, MENU_Y0 + n * MENU_ROW + 4);
        g->printf("+%d", total - n);
    }
}

// ---- Botao de limpeza de contexto (pagina 1) ----
// Fica a direita do percentual grande, no unico retangulo vazio desta pagina:
// o numero ocupa x=20..128 e o menu comeca em 330.
//
// Este e o primeiro lugar do painel que AGE em vez de so mostrar, e por isso
// tem dois toques. O primeiro arma, o segundo dispara. Uma compactacao nao e
// destrutiva, mas custa tempo e interrompe o turno — e a tela vive na parede,
// onde uma manga de camisa passa por cima dela sem querer.
// Quem conta o tempo do armado e o laco principal (ARMADO_MS em main.cpp): o
// desenho so recebe o resultado.
//
// x=176 e nao 152: o percentual grande e fonte 6, e em "100%" ele mede 144 px a
// partir de x=20 — ou seja, termina em 164. Com o botao em 152 os dois se
// encostavam exatamente no dia em que a janela de contexto enchesse.
// A COLUNA DE BOTOES desta pagina, encostada na margem do menu. Ela comeca em
// x=176 porque o percentual em corpo 6 ocupa ate ~x=128 e a barra vai ate
// y=128 — este retangulo e o que sobra.
//
// Em cima fica VER TERMINAL e embaixo COMPACTAR, e nao o contrario: o de cima
// e o que existe SEMPRE, e o de baixo so acima de 50% de contexto. Com o raro
// em cima, o comum mudaria de altura conforme o contexto subisse — um botao
// que anda sozinho e um botao que se erra.
const int BTN_X = 176;
const int TB_Y = 52,  TB_H = 40;      // VER TERMINAL
const int BTN_Y = 96, BTN_H = 30;     // COMPACTAR
const int BTN_W = 144;

// O botao so existe quando ha o que compactar.
//
// Abaixo de 50% a compactacao custa mais do que devolve: ela interrompe o turno
// e joga fora o detalhe da conversa para recuperar espaco que ainda sobra. Um
// botao sempre aceso convidaria a apertar exatamente quando nao adianta.
//
// O corte e a faixa AMARELA, e nao um numero solto: e a mesma fronteira que ja
// pinta o percentual desta pagina, entao o botao aparece no instante em que o
// numero deixa de ser verde. Duas regras diferentes para a mesma pergunta
// seriam duas coisas para manter — e uma para explicar.
//
// Enquanto a limpeza acontece ele fica de pe de qualquer jeito: e ali que a
// tela diz que ela esta acontecendo, e o contexto ja caiu abaixo do corte
// justamente por causa dela.
bool botaoVisivel(const Status &s, int selected) {
    if (s.cleaning) return true;
    if (s.agents.empty()) return false;
    const Agent &a = s.agents[selected];
    return a.hasContext && a.level != Level::Green;
}

void drawCleanButton(Arduino_Canvas *g, const Status &s, bool armado) {
    const bool limpando = s.cleaning;
    // Armado em amarelo, limpando em laranja, parado em cinza: as tres cores
    // que o resto do painel ja usa para "atencao", "acontecendo" e "inerte".
    const uint16_t cor = limpando ? LARANJA : (armado ? C_YELL : TRACK);
    const char *txt = limpando ? "LIMPANDO" : (armado ? "CONFIRMA?" : "COMPACTAR");

    g->fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 8, CARD);
    g->drawRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 8, cor);
    // Armado ganha um segundo contorno: em pe, a um metro da tela, a diferenca
    // de cor sozinha nao se ve.
    if (armado && !limpando)
        g->drawRoundRect(BTN_X + 2, BTN_Y + 2, BTN_W - 4, BTN_H - 4, 6, cor);

    g->setTextColor(limpando || armado ? cor : MUTED);
    g->setTextSize(2);
    const int larg = (int)strlen(txt) * 12;
    g->setCursor(BTN_X + (BTN_W - larg) / 2, BTN_Y + (BTN_H - 16) / 2);
    g->print(txt);
}

// ---- O bloqueio no lugar do contexto ----
// Quando o agente selecionado parou esperando aprovacao, a pergunta dele toma a
// coluna esquerda desta pagina — o percentual, a barra, repo, branch e modelo
// saem. Nao e falta de espaco: e que nenhum deles responde a unica pergunta que
// importa nesse instante, que e "o que ele quer de mim". Respondido, o bloco de
// sempre volta sozinho, porque o agente deixa de estar bloqueado.
const int BQ_X   = 20;
const int BQ_W   = MENU_X - 40;
const int BQ_COLS = BQ_W / 6;              // caracteres por linha, tamanho 1
// A pergunta comeca ABAIXO da faixa do botao de terminal (y=52..92): ele existe
// nas duas montagens desta pagina e no mesmo lugar, entao e o texto que se
// acomoda a ele, e nao o contrario.
const int BQ_TEXTO_Y = 96;
// Topo FIXO dos botoes, e nao "logo abaixo da pergunta". Uma pergunta de uma
// linha deixa um vao aqui, e isso e de proposito: com o topo variavel, o botao
// mudaria de lugar quando a pergunta mudasse de tamanho — e o dedo ja estaria a
// caminho do lugar antigo.
const int BQ_TOPO = 134;
const int BQ_FIM  = 255;                   // acima do rodape
const int BQ_GAP  = 6;
const int BQ_ALT_MAX = 44;
const int BQ_ALT_MIN = 20;

// Geometria de UM botao de opcao. Esta funcao e usada pelo desenho E pelo
// toque: duas contas separadas divergem com o tempo, e divergir aqui significa
// tocar num botao e responder outro.
bool bloqueioBotao(int i, int total, int &y, int &h) {
    if (total <= 0 || i < 0 || i >= total) return false;
    int alt = (BQ_FIM - BQ_TOPO + BQ_GAP) / total - BQ_GAP;
    // Teto para que duas opcoes nao virem dois tarjoes, e piso para que cinco
    // nao virem cinco tiras intocaveis.
    if (alt > BQ_ALT_MAX) alt = BQ_ALT_MAX;
    if (alt < BQ_ALT_MIN) return false;
    y = BQ_TOPO + i * (alt + BQ_GAP);
    h = alt;
    return true;
}

// Escreve `txt` quebrando em `cols` caracteres, ate `maxLinhas`. Devolve
// quantas linhas saiu.
int textoQuebrado(Arduino_Canvas *g, int x, int y, int passo, int cols,
                  const char *txt, int maxLinhas) {
    int linhas = 0;
    const char *p = txt;
    while (*p && linhas < maxLinhas) {
        const int n = breakAt(p, cols);
        if (n <= 0) break;
        g->setCursor(x, y + linhas * passo);
        // Controle vira espaco na SAIDA: escrever '\n' aqui moveria o cursor por
        // conta propria e a linha seguinte sairia deslocada, por cima do que
        // ja esta na tela.
        for (int i = 0; i < n; i++)
            g->write(eControleDeCursor(p[i]) ? ' ' : p[i]);
        linhas++;
        p += n;
        while (*p == ' ') p++;
    }
    return linhas;
}

// Declarado aqui porque a definicao mora abaixo, junto do card de sessoes: o
// chip de ORIGEM e o mesmo desenho nos dois lugares, e duplica-lo para evitar
// esta linha seria pior.
int drawChip(Arduino_Canvas *g, int x, int y, const std::string &txt,
             uint16_t corTxt, int xLimite);

void drawBloqueio(Arduino_Canvas *g, const Status &s, int opcaoArmada) {
    const Bloqueio &b = s.bloqueio;

    // A linha de titulo vira a instrucao quando ha opcao armada. Ela e o unico
    // lugar desta pagina que sobra livre a essa altura — abaixo esta a pergunta
    // e a direita, o botao de terminal. E o aviso importa mais que o rotulo:
    // quem armou ja sabe que precisa dele.
    g->setTextColor(opcaoArmada ? C_YELL : C_RED);
    g->setTextSize(1);
    g->setCursor(BQ_X, 58);
    g->print(opcaoArmada ? "CONFIRMAR? TOQUE DE NOVO" : "PRECISA DE VOCE");

    // De qual maquina e o agente que precisa de voce. So quando nao ha opcao
    // armada: o aviso de confirmacao ja tomou a linha.
    if (!opcaoArmada && !tagDe(b.tag).empty())
        drawChip(g, BQ_X + 15 * 6 + 8, 55, tagDe(b.tag), corDaTag(b.origem),
                 BQ_X + BQ_W);

    // A pergunta em tres linhas no maximo. O servidor ja corta em 200 bytes;
    // aqui o corte e de espaco vertical, e o que sobrar fica de fora.
    g->setTextColor(fgColor());
    g->setTextSize(1);
    if (b.pergunta.empty()) {
        g->setTextColor(MUTED);
        g->setCursor(BQ_X, BQ_TEXTO_Y);
        // A API nao conseguiu ler a tela. Dizer isso e melhor do que uma area
        // vazia que parece defeito do painel.
        g->print("(nao deu para ler a tela dele)");
    } else {
        textoQuebrado(g, BQ_X, BQ_TEXTO_Y, 11, BQ_COLS, b.pergunta.c_str(), 3);
    }

    if (b.opcoes.empty()) {
        // Bloqueado, mas o que esta na tela nao e um seletor navegavel. Sem
        // botao: um Enter numa tela que nao esperava Enter responde uma
        // pergunta que ninguem fez.
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(BQ_X, BQ_TOPO + 8);
        g->print("a tela dele nao tem opcoes numeradas.");
        g->setCursor(BQ_X, BQ_TOPO + 22);
        g->print("abra o TERMINAL para ver o que ele pede.");
        return;
    }

    const int total = (int)b.opcoes.size();
    for (int i = 0; i < total; i++) {
        int y = 0, h = 0;
        if (!bloqueioBotao(i, total, y, h)) break;
        const Opcao &o = b.opcoes[i];
        const bool armada = (opcaoArmada == o.n);

        g->fillRoundRect(BQ_X, y, BQ_W, h, 8, CARD);
        g->drawRoundRect(BQ_X, y, BQ_W, h, 8, armada ? C_YELL : TRACK);
        // Armada ganha um segundo contorno, como o botao de limpeza: em pe, a
        // um metro da tela, a diferenca de cor sozinha nao se ve.
        if (armada) g->drawRoundRect(BQ_X + 2, y + 2, BQ_W - 4, h - 4, 6, C_YELL);

        // O numero da opcao a esquerda, o rotulo ao lado. O numero e o mesmo
        // que esta na tela do agente: quem estiver olhando os dois ve o par.
        g->setTextColor(armada ? C_YELL : LARANJA);
        g->setTextSize(2);
        g->setCursor(BQ_X + 8, y + (h - 16) / 2);
        g->printf("%d", o.n);

        const int tx = BQ_X + 28;
        const int cols = (BQ_X + BQ_W - 8 - tx) / 6;
        // Duas linhas de rotulo cabem nos botoes altos; nos baixos, uma so.
        const int maxL = h >= 30 ? 2 : 1;
        g->setTextColor(armada ? C_YELL : fgColor());
        g->setTextSize(1);
        const int usadas = textoQuebrado(g, tx, y + (h - (maxL * 10 - 2)) / 2 + 1,
                                         10, cols, o.rotulo.c_str(), maxL);
        // A opcao que abre campo de texto nao resolve o bloqueio, so troca de
        // pergunta. Dizer isso antes do toque evita a decepcao depois dele.
        if (o.texto && usadas < maxL) {
            g->setTextColor(MUTED);
            g->setCursor(tx, y + (h - (maxL * 10 - 2)) / 2 + 1 + usadas * 10);
            g->print("(abre campo de texto)");
        }
    }

}

// ---- Botao de entrar no modo terminal ----
// No TOPO da coluna de botoes, o lugar mais alcancavel desta pagina — e o mesmo
// retangulo nas duas montagens dela, com o bloco de contexto e com a pergunta
// do bloqueio. Ele nao anda: em modo bloqueio o COMPACTAR nao e desenhado, e a
// pergunta e que comeca abaixo desta faixa.

// So existe quando ha para onde apontar. Sem pane do herdr nao ha tela para
// ler, e um botao que abre uma tela vazia e pior do que nenhum botao.
bool terminalVisivel(const Status &s, int selected) {
    if (selected < 0 || selected >= (int)s.agents.size()) return false;
    return !s.agents[selected].paneId.empty();
}

void drawTerminalButton(Arduino_Canvas *g) {
    g->fillRoundRect(BTN_X, TB_Y, BTN_W, TB_H, 8, CARD);
    g->drawRoundRect(BTN_X, TB_Y, BTN_W, TB_H, 8, TRACK);
    g->setTextColor(MUTED);
    g->setTextSize(2);
    const char *txt = "TERMINAL";
    const int larg = (int)strlen(txt) * 12;
    g->setCursor(BTN_X + (BTN_W - larg) / 2, TB_Y + (TB_H - 16) / 2);
    g->print(txt);
}

void drawRow(Arduino_Canvas *g, int y, const char *label, const char *value) {
    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(20, y);
    g->print(label);
    g->setTextColor(fgColor());
    g->setTextSize(2);
    g->setCursor(96, y - 4);
    // Trunca para nao invadir o menu da direita: "Opus 5 (1M context)" sozinho
    // ja encosta nele.
    const int maxCh = (MENU_X - 96 - 8) / 12;
    std::string v = (value && value[0]) ? value : "-";
    if ((int)v.size() > maxCh) v = v.substr(0, maxCh - 1) + "~";
    g->print(v.c_str());
}


// Terceiro card da primeira tela: quem esta aberto agora, e em que estado.
//
// Ele tomou o lugar do card de custo do dia. A troca e de utilidade por
// utilidade: o custo ja e um numero que so se olha de vez em quando, e vive
// tambem no nivel do Clawd da quarta tela; ja "quem esta rodando e quem parou"
// e a pergunta que faz alguem olhar o painel de longe. Repetir a coluna da
// segunda tela aqui nao e redundancia — e o que torna a PRIMEIRA tela
// suficiente para a olhada rapida, sem precisar deslizar.
//
// Sem selecao aqui, ao contrario do menu da outra pagina: esta tela nao tem
// agente selecionado, e destacar um deles insinuaria um estado que nao existe.
// Esforco em duas letras, para caber num chip.
std::string effortCurto(const std::string &e) {
    if (e == "XHigh")  return "XH";
    if (e == "High")   return "Hi";
    if (e == "Medium") return "Md";
    if (e == "Low")    return "Lo";
    if (e == "Max")    return "Mx";
    return e;
}

// Um chip: retangulo arredondado com texto em corpo 1. Devolve a largura
// ocupada, ou 0 quando nao cabe ate `xLimite` — encadeie somando o retorno.
int drawChip(Arduino_Canvas *g, int x, int y, const std::string &txt,
             uint16_t corTxt, int xLimite) {
    if (txt.empty()) return 0;
    const int cw = (int)txt.size() * 6 + 8;
    if (x + cw > xLimite) return 0;
    g->fillRoundRect(x, y, cw, 14, 4, TRACK);
    g->setTextColor(corTxt);
    g->setTextSize(1);
    g->setCursor(x + 4, y + 3);
    g->print(txt.c_str());
    return cw;
}

// O mesmo chip, mas CORTANDO o texto em vez de desistir dele.
//
// Existe por causa do modelo dos agentes que nao sao o Claude. "Claude Opus
// 4.6" pede 98 px e sobram 74 depois do chip da maquina: com `drawChip` o chip
// inteiro sumia, e a linha do Codex e a do Antigravity apareciam sem modelo
// nenhum — que foi exatamente o defeito visto na placa. Um nome cortado ainda
// diz qual modelo e; a ausencia dele nao diz nada.
//
// So o modelo usa esta variante. A tag da maquina e o esforco sao curtos e
// fixos, e cortar um deles seria perder o dado inteiro.
int drawChipCortando(Arduino_Canvas *g, int x, int y, const std::string &txt,
                     uint16_t corTxt, int xLimite) {
    if (txt.empty()) return 0;
    const int cabe = (xLimite - x - 8) / 6;
    if (cabe < 3) return 0;              // menos que tres letras nao informa
    if ((int)txt.size() <= cabe)
        return drawChip(g, x, y, txt, corTxt, xLimite);
    return drawChip(g, x, y, txt.substr(0, cabe), corTxt, xLimite);
}

// Os planos do Status no formato que a lib grupos entende. Duas structs
// separadas de proposito: `lib/grupos` nao pode depender do formato do payload,
// senao a mudanca de um campo do servidor arrastaria a lib de agrupamento
// junto.
std::vector<grupos::Plano> planosDe(const Status &s) {
    std::vector<grupos::Plano> p;
    p.reserve(s.planos.size());
    for (const PlanoConta &c : s.planos)
        p.push_back({c.agente, c.rotulo});
    return p;
}

// O plano da conta ao lado do rotulo do card, no caso de um provedor so.
// `xTexto` e onde ele comeca; `xLim`, onde ele nao pode passar.
//
// TRUNCA em vez de invadir a borda: o cabecalho do card deitado tem 115 px
// uteis, e "SESSOES 4" ja come 62 deles — "Enterprise" com o "- " na frente
// pede 72 e sairia pela direita do card. Cortado ainda se le; derramado por
// cima da moldura, nao.
void drawPlanoUnico(Arduino_Canvas *g, int xTexto, int y, int xLim,
                    const std::string &plano) {
    const int cabe = (xLim - xTexto) / 6;
    if (cabe < 4) return;                  // nem "- Ma" cabe: melhor nada
    std::string txt = "- " + plano;
    if ((int)txt.size() > cabe) txt.resize(cabe);
    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(xTexto, y);
    g->print(txt.c_str());
}

// O cabecalho de um grupo: rotulo a esquerda, plano a direita, filete ligando
// os dois. Corpo 1 para nao competir com os nomes de repo, que sao quem manda
// no card. `w` e a largura util da linha, a partir de `x`.
//
// O plano ausente vira "-" e nao string vazia: a lacuna diz "nao se sabe", e um
// espaco em branco leria como se o grupo nao tivesse plano nenhum.
// A altura da faixa de cabecalho de grupo. Constante, e nao numero solto,
// porque ela e lida em TRES lugares: o desenho da faixa, a centragem do icone
// dentro dela, e a conta de quantas linhas cabem no card (nas duas telas). Um
// deles fora de sincronia com os outros e cabecalho sobrepondo sessao.
// 16 e nao 14: os icones passaram a vir dos SVGs oficiais, e o knot da OpenAI
// so se le a partir de 12 px de altura (abaixo disso as seis alcas se fundem
// numa mancha). Com 12 px de arte, 14 de faixa deixavam 1 px de folga de cada
// lado — o icone encostava nas duas bordas e a faixa lia como aperto. Os 2 px
// a mais custam 6 px de tela com tres grupos.
const int H_CAB = 16;

// Mistura a cor da marca com o fundo da faixa na proporcao do alfa. Os dois
// lados sao decompostos do MESMO jeito, do RGB565 de volta para 8 bits, para
// que alfa 0 devolva exatamente TRACK — decompor so um deles deixava franja de
// um degrau em volta de cada icone.
// `fundo` e a cor sobre a qual o icone assenta. Por padrao e o TRACK da faixa
// de cabecalho; a fila passa o SUBCARD, porque la o icone mora dentro do
// cartao da sessao — misturar contra o fundo errado devolve exatamente a franja
// de um degrau que este cuidado existe para evitar.
uint16_t misturaNaFaixa(uint16_t cor, uint8_t a, uint16_t fundo = TRACK) {
    const int cr = ((cor   >> 11) & 0x1F) * 255 / 31;
    const int cg = ((cor   >>  5) & 0x3F) * 255 / 63;
    const int cb = ( cor          & 0x1F) * 255 / 31;
    const int fr = ((fundo >> 11) & 0x1F) * 255 / 31;
    const int fg = ((fundo >>  5) & 0x3F) * 255 / 63;
    const int fb = ( fundo        & 0x1F) * 255 / 31;
    return RGB565((cr * a + fr * (255 - a)) / 255,
                  (cg * a + fg * (255 - a)) / 255,
                  (cb * a + fb * (255 - a)) / 255);
}

// O icone de um fornecedor, na cor da marca, com o meio-tom da mascara.
void drawIconeProvedor(Arduino_Canvas *g, int x, int y,
                       const provedores::Icone &ic, uint16_t cor,
                       uint16_t fundo = TRACK, int esc = 1) {
    for (int r = 0; r < ic.h; r++)
        for (int c = 0; c < ic.w; c++) {
            // Os arredondamentos da reducao deixam lixo de 1 ou 2 no fundo
            // vazio. Pintar isso nao muda o pixel (o resultado quantiza de
            // volta para TRACK) e so custa chamada; o corte tambem garante que
            // o retangulo do icone nao pise no fundo da faixa.
            const uint8_t a = ic.alfa[r * ic.w + c];
            if (a >= 8) g->fillRect(x + c * esc, y + r * esc, esc, esc,
                                    misturaNaFaixa(cor, a, fundo));
        }
}

// O cabecalho de um grupo: uma FAIXA de fundo com o icone do fornecedor na
// esquerda e o plano da conta na direita.
//
// A faixa substituiu um filete que atravessava a tela entre o rotulo e o
// plano. O traco tinha que competir por largura com o nome do grupo e com a
// contagem, e o resultado eram tres coisas disputando 12 px de altura. Um
// fundo um degrau acima do card separa sem disputar nada.
//
// O icone substituiu o nome escrito: "CLAUDE" custava 36 px de largura, e o
// icone faz o mesmo trabalho em 12 a 16. A contagem do grupo saiu junto —
// quantas sessoes sao se ve contando as linhas logo abaixo, que estao na tela.
//
// `w` e a largura util da linha, a partir de `x`.
void drawCabecalhoGrupo(Arduino_Canvas *g, int x, int y, int w,
                        const grupos::Linha &l) {
    // A faixa sangra 4 px para cada lado do texto do card: ela precisa ler
    // como uma barra que atravessa o bloco, e nao como mais uma linha indentada
    // igual as sessoes.
    //
    // A altura da faixa e `H_CAB`, e o porque de ela ser 16 esta la em cima:
    // e a arte mais alta (12 px) mais uma folga que se ve dos dois lados.
    g->fillRect(x - 4, y - 2, w + 8, H_CAB, TRACK);

    const provedores::Icone ic = provedores::iconeDe(l.cli);
    const uint16_t cor = provedores::corDe(l.cli);

    // O icone centrado na faixa pela ALTURA DELE, e nao por um numero fixo: as
    // artes tem alturas diferentes (o Claude e 5, as outras 12, porque cada
    // logotipo tem a proporcao que tem), e centrar todas pelo mesmo valor
    // cortava a mais alta contra a borda de cima.
    int cx = x;
    if (ic.w) {
        drawIconeProvedor(g, cx, y - 2 + (H_CAB - ic.h) / 2, ic, cor);
        cx += ic.w + 5;
    }

    // O nome do fornecedor por extenso, ao lado do icone. Ele voltou depois de
    // ter saido: o icone sozinho identifica quem ja sabe o que procurar, e um
    // logotipo de 16x10 nao le como "Anthropic" para mais ninguem. Na cor da
    // marca, como o icone — os dois sao a mesma etiqueta.
    //
    // Na DejaVu, e nao no corpo 1 da grade: com a fonte embutida o nome saia
    // com metade da altura do icone ao lado dele, e lia como legenda em vez de
    // etiqueta. E a mesma fonte dos nomes de repo logo abaixo, entao a faixa
    // deixa de ter um corpo so dela. A LINHA NAO MUDOU: `H_CAB` continua 16, e
    // a fonte cabe porque sua caixa inteira (`d` no topo, `g` embaixo) mede 14.
    const std::string nome = provedores::nomeDe(l.cli);
    const int wPlano = (int)l.plano.size() * 6;
    const int xPlano = x + w - wPlano;
    if (!nome.empty()) {
        g->setFont(&DejaVuSans7pt7b);
        g->setTextSize(1);
        g->setTextColor(cor);

        // O nome cede se colidir com o plano: o plano e a informacao que este
        // cabecalho existe para trazer, e o nome ja tem o icone o apoiando. O
        // corte e por MEDIDA e nao por contagem de letras — a DejaVu e
        // proporcional, e dividir por uma largura fixa cortaria cedo demais.
        std::string txt = nome;
        int16_t tx1, ty1; uint16_t tw, th;
        while (!txt.empty()) {
            g->getTextBounds(txt.c_str(), 0, 0, &tx1, &ty1, &tw, &th);
            if ((int)tw <= xPlano - 8 - cx) break;
            txt.pop_back();
        }
        if (!txt.empty()) {
            // `y + 10` e a BASELINE, nao o topo: com a fonte da grade o cursor
            // marcava o canto de cima, e repetir o `y + 1` daqui jogaria o
            // nome para fora da faixa por baixo. Daqui a caixa sobe 11 px (ate
            // `y - 1`, um dentro da borda) e desce 3 (ate `y + 13`, a ultima
            // linha da faixa) — o rabo do `g` de "Antigravity" e o unico que
            // chega la.
            g->setCursor(cx, y + 10);
            g->print(txt.c_str());
        }
        g->setFont();
    }

    // O plano na direita, em corpo 1. Sobre a faixa ele usa a cor de frente e
    // nao a apagada: aqui ele e o dado, e o resto da linha e etiqueta.
    if (!l.plano.empty() && xPlano > cx) {
        g->setTextSize(1);
        g->setTextColor(fgColor());
        g->setCursor(xPlano, y + 1);
        g->print(l.plano.c_str());
    }
}

void drawCardSessoes(Arduino_Canvas *g, int x, int y, int w, int h,
                     const Status &s) {
    g->fillRoundRect(x, y, w, h, 10, CARD);

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(x + 14, y + 14);
    g->print("SESSOES");

    // O total logo ao lado do rotulo, e nao junto dele: o rotulo e apagado
    // porque e legenda, e o numero e DADO — a mesma separacao que os outros
    // dois cards fazem entre o titulo e o percentual.
    //
    // Ele responde o que a lista abaixo nao responde sozinha quando nao cabe
    // todo mundo. O "+N" do rodape do card diz quantos ficaram de fora; este
    // diz quantos existem, que e a pergunta que se faz primeiro.
    char total[8];
    snprintf(total, sizeof(total), "%d", (int)s.agents.size());
    g->setTextColor(s.agents.empty() ? MUTED : fgColor());
    g->setCursor(x + 14 + 7 * 6 + 8, y + 14);      // depois de "SESSOES"
    g->print(total);

    if (s.agents.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(x + 14, y + 40);
        g->print("-");
        return;
    }

    // Duas linhas por sessao: o repo em cima, modelo e esforco em chips embaixo.
    // 38 px cabe quatro sessoes inteiras nos 156 px uteis do card; o total ao
    // lado do rotulo ja diz quantas existem, e o "+N" quantas ficaram de fora.
    const int passo = 38;
    const int hCab  = H_CAB;
    // UMA vez por desenho, e nunca dentro do laco: cada chamada aloca o vetor
    // de linhas inteiro, e o card e redesenhado a cada poll.
    const grupos::Lista lista = grupos::montarLista(s.agents, planosDe(s));

    // Com UM provedor so nao ha cabecalho, e o plano vai para o lado do rotulo
    // do card: o caso mais comum e o mais apertado, e gastar 12 px para dizer
    // "CLAUDE" numa tela onde tudo e Claude seria pagar caro por nada.
    if (!lista.planoUnico.empty())
        drawPlanoUnico(g, x + 14 + 7 * 6 + 8 + (int)strlen(total) * 6 + 8,
                       y + 14, x + w - 12, lista.planoUnico);

    int fora = 0;
    const int n = grupos::cabemLinhas(lista.linhas, h - 34, hCab, passo, fora);
    const int xLim = x + w - 12;

    int ly = y + 34;
    for (int i = 0; i < n; i++) {
        const grupos::Linha &linha = lista.linhas[i];

        if (linha.cabecalho) {
            drawCabecalhoGrupo(g, x + 14, ly, w - 26, linha);
            ly += hCab;
            continue;
        }

        const Agent &a = s.agents[linha.agente];

        // A marca de turno concluido, atras da linha inteira.
        drawNovoLinha(g, a.novo, x + 2, ly - 5, w - 4, passo - 2);
        drawNovoLinha(g, a.novo, x + 2, ly - 5, w - 4, passo - 2);
        drawAvisoLinha(g, a.done, x + 2, ly - 5, w - 4, passo - 2);

        drawEstadoDot(g, x + 14, ly + 8, a.state, a.done);

        // Linha 1: o repo, ainda em corpo 2 para ler de longe.
        g->setTextColor(fgColor());
        g->setTextSize(2);
        g->setCursor(x + 26, ly + 2);
        g->print(a.repo.substr(0, 9).c_str());

        // Linha 2: chips. O chip do AGENTE saiu: o cabecalho do grupo ja diz de
        // que CLI a sessao e, e a largura que ele ocupava passa para o nome do
        // modelo, que era o primeiro a ser cortado na cascata.
        int cx = x + 26;
        {
            // A TAG da maquina, primeiro chip da linha: e o dado que responde
            // "onde isto esta rodando", e vem antes do que o agente e.
            const int cwo = drawChip(g, cx, ly + 19, tagDe(a.tag),
                                     corDaTag(a.origem), xLim);
            if (cwo) cx += cwo + 4;
        }
        int cw = drawChipCortando(g, cx, ly + 19, a.model, fgColor(), xLim);
        if (cw) cx += cw + 4;
        drawChip(g, cx, ly + 19, effortCurto(a.effort), C_YELL, xLim);

        // Mini-barra de contexto embaixo dos chips: cor do nivel, preenchida
        // pelo context%. Fina (3 px) para nao roubar a linha da quarta sessao —
        // a cor e o quanto ela enche ja dizem o contexto de longe.
        const int bx = x + 26, bw = xLim - bx, by = ly + 33;
        g->drawFastHLine(bx, by, bw, TRACK);
        if (a.hasContext && a.contextPct > 0) {
            int fill = bw * a.contextPct / 100;
            if (fill < 2) fill = 2;
            g->fillRect(bx, by - 1, fill, 3, colorOf(a.level));
        }
        ly += passo;
    }

    // Nao coube todo mundo: dizer QUANTOS ficaram de fora e melhor do que uma
    // lista que termina sem aviso e parece completa. `fora` conta AGENTES, e
    // nunca cabecalhos — "+1" tem que significar uma sessao que voce nao esta
    // vendo.
    if (fora > 0) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(x + 14, ly + 2);
        g->printf("+%d", fora);
    }
}

// ---- A pergunta do herdr em TELA CHEIA, no lugar dos 3 cards (P0) ----
// A mesma resposta da P1, mas aqui sem selecao: a P0 nao tem agente escolhido,
// entao mostra o bloqueio CORRENTE (s.bloqueio, um por vez, ja resolvido pela
// API). Ocupa a faixa dos cards (54..244); cabecalho e rodape ficam.
// FUNCOES e nao constantes: em pe o miolo tem outra forma, e a pergunta e a
// unica coisa desta pagina que ja era paramétrica o bastante para acompanhar a
// rotacao sozinha. Deitado ela sobra 158 px de altura para os botoes; em pe,
// 292 — com tres opcoes o botao vai de 47 para 92 px.
const int P0Q_X       = 20;
const int P0Q_GAP     = 8;
// Sem teto: com poucas opcoes os botoes devem crescer e tomar o miolo inteiro,
// que e o que torna o alvo grande o bastante para nao errar o toque.
const int P0Q_ALT_MIN = 22;

int p0qW()    { return display::telaW() - 40; }
int p0qCols() { return p0qW() / 6; }               // caracteres em corpo 1
// A pergunta e o titulo desta tela, em corpo 1: ela CONTEXTUALIZA, e quem
// precisa de tamanho e o botao, que e onde o dedo age. Duas linhas no maximo,
// coladas no topo do miolo para sobrar tudo o que der para os botoes.
//
// Em pe o miolo comeca abaixo da turma (que la mora no topo, ver drawRetrato) e
// termina acima da linha de idade do dado.
int p0qTitY() { return display::retrato() ? 112 : 54; }
// 114 deitado, e nao 78: a pergunta passou a ser escrita em corpo 2 e pede tres
// linhas de 19 px em vez de duas de 11. Os 36 px vem dos botoes, que os tem de
// sobra desde que quatro opcoes deixaram de ser quatro faixas e viraram duas
// colunas — a celula cai de 75 para 57 px e continua o dobro do que era antes.
int p0qTopo() { return display::retrato() ? 176 : 114; }
int p0qFim()  { return display::retrato() ? 438 : 236; }

// Em pe a pergunta usa a fonte PROPORCIONAL, e nao a grade embutida.
//
// A grade so tem multiplos inteiros: corpo 1 sao 8 px e corpo 2 sao 16. Na
// placa, o 1 ficava miudo ao lado de botoes de 60 px — dava para acertar o
// toque de longe e nao para ler o que se estava aprovando — e o 2 ficava um
// pouco grande, comendo altura dos botoes. Nao existe corpo intermediario.
//
// A DejaVu 7pt do projeto tem ~10 px de altura e cai exatamente no meio. Ela ja
// estava na flash (a linha do dia da pagina do Clawd usa a mesma), entao isto
// nao custa espaco — custa medir a quebra, porque proporcional nao tem largura
// fixa de 6 px por caractere. Ver textoQuebradoProp.
const int P0Q_TIT_BASE  = 11;    // do topo pedido ate a linha de base
const int P0Q_TIT_PASSO = 15;
const int P0Q_TIT_MAX   = 3;

// Deitado a pergunta usa a GRADE em corpo 2 — o mesmo corpo dos rotulos dos
// botoes logo abaixo. Em corpo 1 ela media 8 px de altura e nao se lia a um
// metro do painel, que e a distancia de onde ele fica.
//
// O dobro de corpo custa metade das colunas: 36 por linha em vez de 73. A
// terceira linha devolve o que o corpo tirou — 108 caracteres contra os 146 de
// antes — e a API ja corta a pergunta em 200 bytes, entao o que passa disso
// nunca chegou inteiro de qualquer jeito.
const int P0Q_TIT_PASSO_D = 19;   // 16 px de altura mais 3 de respiro
const int P0Q_TIT_MAX_D   = 3;

// Escreve quebrando por largura MEDIDA, e nao por contagem de caracteres.
//
// A fonte tem que estar setada antes: e ela que `getTextBounds` mede. `y` e a
// LINHA DE BASE da primeira linha, e nao o topo — com GFXfont o cursor e o
// baseline, ao contrario da grade embutida.
int textoQuebradoProp(Arduino_Canvas *g, int x, int y, int passo, int larg,
                      const std::string &txt0, int maxLinhas) {
    // Sem caractere de controle. Quem desenha conta as linhas e poe o cursor
    // onde quer, mas `print` trata '\n' sozinho e pula linha por conta
    // propria — furando o limite e escrevendo por cima do que vem abaixo. O
    // parse ja limpa (ver umaLinha em status.cpp); isto e a segunda tranca,
    // porque a funcao e publica e o proximo texto pode nao vir de la.
    std::string txt;
    txt.reserve(txt0.size());
    for (char c : txt0) txt += eControleDeCursor(c) ? ' ' : c;

    int linhas = 0;
    size_t p = 0;
    while (p < txt.size() && linhas < maxLinhas) {
        size_t corte = txt.size() - p;
        while (corte > 0) {
            int16_t x1, y1; uint16_t w, h;
            g->getTextBounds(txt.substr(p, corte).c_str(), 0, 0, &x1, &y1, &w, &h);
            if ((int)w <= larg) break;
            // Recua ate o espaco anterior. Sem espaco aproveitavel corta seco,
            // um caractere por vez: uma palavra partida e ruim, escrever para
            // fora da area e pior.
            const size_t esp = txt.rfind(' ', p + corte - 1);
            corte = (esp != std::string::npos && esp > p) ? esp - p : corte - 1;
        }
        if (corte == 0) break;
        g->setCursor(x, y + linhas * passo);
        g->print(txt.substr(p, corte).c_str());
        linhas++;
        p += corte;
        while (p < txt.size() && txt[p] == ' ') p++;
    }
    return linhas;
}

// Geometria de UM botao — usada pelo desenho E pelo toque, para nao divergirem.
//
// Deitado e com quatro opcoes ou mais, a grade vira DUAS COLUNAS: o botao dobra
// de altura sem tirar a fileira de bichos do rodape (ver layout::gradeColunas).
// A aritmetica mora em lib/layout porque e o que da para conferir no PC — aqui
// fica so a area util, que depende da rotacao.
bool perguntaP0Botao(int i, int total, Alvo &out) {
    Grade g;
    g.x      = P0Q_X;
    g.larg   = p0qW();
    g.topo   = p0qTopo();
    g.fim    = p0qFim();
    g.gap    = P0Q_GAP;
    g.altMin = P0Q_ALT_MIN;
    g.cols   = gradeColunas(total, !display::retrato());
    return gradeCelula(g, i, total, out);
}

void drawPerguntaP0(Arduino_Canvas *g, const Status &s, int opcaoArmada) {
    const Bloqueio &b = s.bloqueio;

    // A PERGUNTA e o titulo, em corpo 2 e no topo do miolo. Duas linhas no
    // maximo: a terceira empurraria os botoes, e sao eles que precisam do
    // espaco. Armada, ela vira o aviso de confirmacao — mesmo lugar, em
    // amarelo, sem faixa extra.
    // O titulo desta tela. Uma so decisao de cor e texto, dois desenhos: em pe
    // com a fonte proporcional, deitado com a grade de sempre.
    const bool emPe = display::retrato();
    std::string titulo;
    uint16_t    corTit;
    if (opcaoArmada) {
        corTit = C_YELL;
        titulo = emPe ? "TOQUE DE NOVO PARA CONFIRMAR"
                      : "TOQUE DE NOVO NA MESMA OPCAO PARA CONFIRMAR";
    } else if (b.pergunta.empty()) {
        corTit = MUTED;
        titulo = "(nao deu para ler a tela dele)";
    } else {
        corTit = fgColor();
        titulo = b.pergunta;
    }

    g->setTextColor(corTit);
    g->setTextSize(1);
    if (emPe) {
        g->setFont(&DejaVuSans7pt7b);
        textoQuebradoProp(g, P0Q_X, p0qTitY() + P0Q_TIT_BASE, P0Q_TIT_PASSO,
                          p0qW(), titulo, P0Q_TIT_MAX);
        // OBRIGATORIO: a fonte e do canvas inteiro, e os botoes sao desenhados
        // logo abaixo. Sem voltar para a embutida, a aritmetica de 6 px por
        // caractere que mede os rotulos passaria a mentir.
        g->setFont();
    } else {
        // OBRIGATORIO voltar ao corpo 1 depois: os botoes medem o rotulo por
        // conta propria e o `setTextSize` e do canvas inteiro.
        g->setTextSize(2);
        textoQuebrado(g, P0Q_X, p0qTitY(), P0Q_TIT_PASSO_D, p0qW() / 12,
                      titulo.c_str(), P0Q_TIT_MAX_D);
        g->setTextSize(1);
    }

    // Quem travou, no rodape do miolo e alinhado A DIREITA: e contexto, nao
    // decisao — encostado na margem ele informa sem disputar com os botoes.
    for (const Agent &a : s.agents) {
        if (a.id == b.agentId) {
            std::string quem = a.repo;
            if (!a.agent.empty())  quem += " " + a.agent;
            if (!a.model.empty())  quem += " " + a.model;
            if (!a.effort.empty()) quem += " " + effortCurto(a.effort);
            const int qx = P0Q_X + p0qW() - (int)quem.size() * 6;
            // De qual maquina e quem travou, colado na assinatura dele. Vazio
            // com uma fonte so — la nao ha duvida de origem para desfazer.
            const std::string &tag = tagDe(b.tag);
            if (!tag.empty())
                drawChip(g, qx - (int)tag.size() * 6 - 8 - 6, p0qFim() + 1,
                         tag, corDaTag(b.origem), qx);
            g->setTextColor(MUTED);
            g->setTextSize(1);
            g->setCursor(qx, p0qFim() + 4);
            g->print(quem.c_str());
            break;
        }
    }

    if (b.opcoes.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        // QUEBRADO por medida, e nao em linhas fixas. Escritas soltas, as duas
        // frases do modo em pe passavam da margem direita: 54 caracteres a 6 px
        // dao 324, e a tela em pe tem 320. O painel ignora recorte, entao o que
        // passa nao some — reaparece do outro lado, por cima da linha seguinte.
        //
        // Em pe nao HA aba 2: mandar para la seria mandar para um lugar que nao
        // existe, e a saida e girar a tela pelo bicho do cabecalho. Tudo em
        // ASCII, que e o que as fontes do painel cobrem.
        textoQuebrado(g, P0Q_X, p0qTopo() + 8, 12, p0qCols(),
                      display::retrato()
                          ? "a tela dele nao tem opcoes numeradas. toque duas "
                            "vezes no bicho do topo para deitar a tela e abrir "
                            "o TERMINAL na aba 2."
                          : "a tela dele nao tem opcoes numeradas - abra o "
                            "TERMINAL na aba 2.",
                      4);
        return;
    }

    // Botoes SEM teto de altura: com duas opcoes eles viram dois tarjoes de
    // ~60 px, que e o alvo que nao se erra em pe. Deitado, a partir de quatro
    // opcoes eles se repartem em duas colunas (ver perguntaP0Botao).
    const int total = (int)b.opcoes.size();
    const int qw = p0qW();
    for (int i = 0; i < total; i++) {
        Alvo a;
        if (!perguntaP0Botao(i, total, a)) break;
        const int y = a.y, h = a.h;
        const Opcao &o = b.opcoes[i];
        const bool armada = (opcaoArmada == o.n);

        g->fillRoundRect(a.x, y, a.w, h, 10, CARD);
        g->drawRoundRect(a.x, y, a.w, h, 10, armada ? C_YELL : TRACK);
        if (armada) g->drawRoundRect(a.x + 2, y + 2, a.w - 4, h - 4, 8, C_YELL);

        // Numero e rotulo crescem com a altura do botao: com poucas opcoes o
        // botao vira um tarjao e o texto acompanha, em vez de ficar uma legenda
        // perdida no meio de um retangulo enorme.
        const int nsz = h >= 60 ? 4 : (h >= 40 ? 3 : 2);
        g->setTextColor(armada ? C_YELL : LARANJA);
        g->setTextSize(nsz);
        g->setCursor(a.x + 16, y + (h - nsz * 8) / 2);
        g->printf("%d", o.n);

        const int tx  = a.x + 16 + nsz * 6 + 16;
        // TETO DE CORPO 2 EM PE. La o botao chega a 130 px com duas opcoes, e o
        // corpo 3 que essa altura liberava dava 15 caracteres por linha — os
        // rotulos vinham cortados no meio da palavra dentro de um botao com
        // metade dele vazio. O que o botao grande compra e alvo para o dedo, e
        // nao letra grande: quem precisa ser lido e o texto, e ele cabe inteiro
        // em corpo 2.
        //
        // O corpo 3 exige ALTURA E LARGURA INTEIRA. Numa das duas colunas o
        // botao tem 75 px de altura e 216 de largura: a altura sozinha
        // liberaria o corpo 3, e ele daria 8 caracteres por linha — corta o
        // rotulo mais curto do AskUserQuestion. Quem manda na letra e a coluna
        // mais estreita das duas, e nao a mais alta.
        const int lsz = display::retrato() ? (h >= 34 ? 2 : 1)
                                           : (h >= 60 && a.w >= qw ? 3
                                                                   : (h >= 34 ? 2 : 1));
        const int cols = (a.x + a.w - 12 - tx) / (6 * lsz);
        // Rotulo longo usa quantas linhas couberem, ate tres. Antes o teto era
        // dois, e um rotulo de tres linhas era cortado num botao que tinha
        // altura de sobra para ele.
        const int passo = 8 * lsz + 3;
        int maxL = (h - 8) / passo;
        if (maxL > 3) maxL = 3;
        if (maxL < 1) maxL = 1;
        g->setTextColor(armada ? C_YELL : fgColor());
        g->setTextSize(lsz);
        // Centra o bloco de texto (1 ou 2 linhas) na altura do botao.
        const int th = maxL * passo - (passo - 8 * lsz);
        textoQuebrado(g, tx, y + (h - th) / 2, passo, cols, o.rotulo.c_str(), maxL);
    }
}

void drawPageLimits(Arduino_Canvas *g, const Status &s, int opcaoArmada) {
    // Um agente travado numa pergunta? Ela toma o lugar dos 3 cards, para que
    // responder nao dependa de trocar de aba e selecionar o agente certo.
    if (s.bloqueio.known) {
        drawPerguntaP0(g, s, opcaoArmada);
        return;
    }

    // TRES cards sempre: o terceiro deixou de depender da quebra por modelo da
    // API e passou a mostrar as sessoes, que a placa sempre tem.
    const int n = 3;
    const int cardW = (SCREEN_W - 14 * (n + 1)) / n;

    // 190 de altura: o card vai de 54 a 244, e a turma do rodape comeca em 270
    // (chao 312 menos os 42 do selo). Sobram 26 px de folga, e nada mais mora
    // nessa faixa nesta pagina.
    drawCard(g, 14,                  54, cardW, 190, "5 HORAS", s.session,
             "reseta em", JANELA_5H);
    drawCard(g, 14 * 2 + cardW,      54, cardW, 190, "SEMANA",  s.week,
             "reseta em", JANELA_7D);
    drawCardSessoes(g, 14 * 3 + cardW * 2, 54, cardW, 190, s);
}

// O bloqueio publicado pela API e DESTE agente? A pagina mostra o contexto do
// agente selecionado, entao ela mostra a pergunta do agente selecionado — nao a
// de outro que por acaso tambem parou.
bool bloqueioDe(const Status &s, const Agent &a) {
    return s.bloqueio.known && !s.bloqueio.agentId.empty()
           && s.bloqueio.agentId == a.id;
}

void drawPageContext(Arduino_Canvas *g, const Status &s, int selected,
                     bool botaoArmado, int opcaoArmada) {
    if (s.agents.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(20, 140);
        g->print("nenhum agente ativo");
        return;
    }

    const Agent &a = s.agents[selected];

    // A pergunta toma o lugar do bloco de contexto. O menu da direita fica: e
    // por ele que se troca de agente, inclusive para sair de um bloqueado.
    if (bloqueioDe(s, a)) {
        drawBloqueio(g, s, opcaoArmada);
        // O botao de terminal fica DE PE aqui de proposito: ler a tela do
        // agente e mais util quando ele esta travado do que quando esta
        // tranquilo — e frequentemente e o unico jeito de entender a pergunta.
        if (terminalVisivel(s, selected)) drawTerminalButton(g);
        drawMenu(g, s, selected);
        return;
    }

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(20, 58);
    char rotCtx[32];
    snprintf(rotCtx, sizeof(rotCtx), "CONTEXT  (%d de %d)", selected + 1,
             (int)s.agents.size());
    g->print(rotCtx);

    // A TAG da maquina do agente selecionado, ao lado do rotulo — o mesmo chip
    // que o card de sessoes da primeira tela mostra por linha. O limite e a
    // coluna de botoes (BTN_X): nao cabendo, ele some em vez de encostar nela.
    drawChip(g, 20 + (int)strlen(rotCtx) * 6 + 8, 55, tagDe(a.tag),
             corDaTag(a.origem), BTN_X - 6);

    // O percentual do AGENTE selecionado, nao o agregado do topo.
    Metric m;
    m.pct   = a.contextPct;
    m.level = a.level;
    m.known = a.hasContext;

    g->setTextColor(a.hasContext ? fgColor() : MUTED);
    g->setTextSize(6);
    g->setCursor(20, 74);
    g->print(pctText(m).c_str());

    drawBar(g, 20, 128, MENU_X - 40, 14, m);
    if (botaoVisivel(s, selected)) drawCleanButton(g, s, botaoArmado);

    drawRow(g, 168, "repo",   a.repo.c_str());
    drawRow(g, 200, "branch", a.branch.c_str());

    // Modelo e esforco na mesma linha: sao a mesma pergunta ("o que esta
    // pensando aqui, e com quanta forca"). Cabem juntos porque a API encurta
    // "Opus 5 (1M context)" para "Opus 5 (1M)" — "Opus 5 (1M) High" da 16
    // caracteres, e a linha comporta 18.
    std::string modelo = a.model;
    if (!a.effort.empty()) modelo += " " + a.effort;
    drawRow(g, 232, "modelo", modelo.c_str());

    // Linha de estado. Cada caso diz exatamente o que se sabe — e o Unknown
    // admite que nao sabe, em vez de chutar "provavelmente bloqueado" como a
    // versao anterior fazia.
    const char *txt = nullptr;
    uint16_t    cor = MUTED;
    switch (a.state) {
        case AgentState::Blocked:
            txt = "BLOQUEADO - esperando voce"; cor = C_RED;  break;
        case AgentState::Idle:
            txt = "turno encerrado";            cor = MUTED;  break;
        case AgentState::Working:
            txt = "trabalhando";                cor = LARANJA; break;
        case AgentState::Unknown:
            // Sem hooks nesta sessao: so da para relatar o silencio.
            if (a.stale) { txt = "sem publicar"; cor = C_YELL; }
            break;
    }
    if (txt) {
        g->setTextColor(cor);
        g->setTextSize(1);
        // Acima de 261, onde comeca o selo do rodape.
        g->setCursor(20, 248);
        if (a.state == AgentState::Unknown) g->printf("%s %s", txt, formatAge(a.age).c_str());
        else                                g->print(txt);
    }

    if (terminalVisivel(s, selected)) drawTerminalButton(g);
    drawMenu(g, s, selected);
}

// Rotulo pequeno e apagado com o valor logo abaixo. `x` e a borda esquerda, ou
// a DIREITA quando `direita` — assim a coluna da direita fica colada na margem
// sem quem chama precisar medir o texto.
void rotuloValor(Arduino_Canvas *g, int x, int y, const char *rotulo,
                 const char *valor, int tam, bool direita) {
    const int lw = (int)strlen(rotulo) * 6;
    const int vw = (int)strlen(valor) * 6 * tam;

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(direita ? x - lw : x, y);
    g->print(rotulo);

    g->setTextColor(fgColor());
    g->setTextSize(tam);
    g->setCursor(direita ? x - vw : x, y + 12);
    g->print(valor);
}

// ---- Pagina do Clawd ----
// Sem moldura: o sprite e desenhado sobre o fundo normal da tela. A primeira
// versao tinha um retangulo arredondado atras dele, para casar com a cor contra
// a qual os sprites foram compostos — e o resultado foi o contrario do
// esperado. O quadro do sprite reserva espaco para o balao de alerta e para os
// "Z" do sono, entao a moldura ficava enorme e vazia, com o bicho encolhido num
// canto. Sem ela, o espaco vazio simplesmente nao existe.
void drawPageClawd(Arduino_Canvas *g, const Status &s) {
    if (!clawd::ready()) {
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(20, 130);
        g->print("SEM O CLAWD");
        g->setTextSize(1);
        g->setCursor(20, 160);
        g->print(clawd::erro()[0] ? clawd::erro() : "cartao sem /clawd");
        return;
    }

    // Em pe o bicho pisa mais baixo (ha altura sobrando) e o teto e a linha do
    // cabecalho do retrato. As colunas, que deitado LADEIAM o bicho, descem
    // para baixo dele: em 320 px de largura nao existe "lado".
    const bool emPe = display::retrato();
    const int  W    = display::telaW();
    if (emPe) clawd::drawIntoEm(g, W / 2, 300, 52);
    else      clawd::drawInto(g);

    const AgentState st   = overallState(s);
    const std::string qual = overallAgent(s);

    const char *txt = "sem sessao";
    uint16_t    cor = MUTED;
    switch (st) {
        case AgentState::Blocked: txt = "BLOQUEADO";   cor = C_RED;   break;
        case AgentState::Working: txt = "trabalhando"; cor = LARANJA; break;
        case AgentState::Idle: txt = "em espera";   cor = MUTED;   break;
        case AgentState::Unknown: if (!s.agents.empty()) txt = "estado desconhecido";
                                  break;
    }

    // Abaixo da linha do chao (238) e do quadro mais alto, que desce ate 246.
    // O sprite pinta o proprio fundo: se o texto ficasse dentro do retangulo
    // dele, seria apagado no quadro seguinte.
    g->setTextColor(g_stale ? MUTED : cor);
    g->setTextSize(2);
    const int larg = (int)strlen(txt) * 12;
    g->setCursor((W - larg) / 2, emPe ? 308 : 252);
    g->print(txt);

    if (!qual.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        const int lw = (int)qual.size() * 6;
        g->setCursor((W - lw) / 2, emPe ? 332 : 272);
        g->print(qual.c_str());
    }

    // Os cumulativos DO MESMO agente cujo nome esta escrito acima, em duas
    // colunas ladeando o bicho, um pouco acima do meio da tela.
    //
    // Margens FIXAS, e nao calculadas a partir do retangulo do sprite. A
    // moldura varia demais — conducting ocupa 152 px de largura e sweeping 414
    // dos 480 — mas o CORPO fica sempre centrado e estreito (o do sweeping tem
    // 168 px), e a moldura larga e quase toda transparente. Entao as colunas
    // caem sobre o vazio da moldura, e nao sobre o caranguejo.
    //
    // Nada e escondido quando o dado envelhece: `fgColor()` esmaece junto com o
    // resto da tela, que e a regra do painel inteiro — dado velho continua
    // util, so precisa parecer velho.
    const int qi = overallIndex(s);
    if (qi < 0) return;
    const Agent &q = s.agents[qi];

    char buf[32];
    const int TOPO = emPe ? 352 : 118;

    // ---- Esquerda: o que este turno consumiu ----
    if (q.hasCost) {
        snprintf(buf, sizeof(buf), "US$ %.2f", q.costUsd);
        rotuloValor(g, 14, TOPO, "CUSTO", buf, 2, false);
    }
    if (q.hasLines) {
        snprintf(buf, sizeof(buf), "+%d/-%d", q.linesAdded, q.linesRemoved);
        rotuloValor(g, 14, TOPO + 42, "LINHAS", buf, 1, false);
    }

    // ---- Direita: o que ele gastou de relogio ----
    if (q.hasApiMs)
        rotuloValor(g, W - 14, TOPO, "API",
                    formatApiTime(q.apiMs).c_str(), 2, true);
    if (q.hasContext) {
        snprintf(buf, sizeof(buf), "%d%%", q.contextPct);
        rotuloValor(g, W - 14, TOPO + 42, "CONTEXTO", buf, 1, true);
    }

    // ---- A linha do DIA, no rodape da pagina ----
    // As colunas acima falam da SESSAO, cumulativa desde que ela abriu. Esta
    // linha fala do DIA, somando todas as sessoes que ja fecharam turnos — vem
    // do livro-caixa e nao dos contadores. Sao perguntas diferentes, entao
    // moram em lugares diferentes.
    //
    // Aqui embaixo e livre nesta pagina: a turma do rodape nao e desenhada na
    // pagina do Clawd, e a idade do dado fica alinhada a direita, a partir de
    // x=369 no caso comum.
    if (!s.works.known || !s.works.trabalhos) return;

    // Fonte proporcional, e so aqui. A embutida do Arduino_GFX e uma grade de
    // 5x7 que serve para numero e rotulo curto; esta linha e uma frase, e frase
    // em fonte de grade fica dura de ler a distancia de onde o painel esta.
    //
    // Com fonte GFX o cursor Y e a LINHA DE BASE. Em 312 a tinta ocupa de 302
    // (topo do 'A') a 315 (pe do 'g'): abaixo das bolinhas de pagina, que
    // terminam em 299, e da idade do dado, e com folga ate a borda.
    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);

    // A frase em PEDACOS, alternando o que e palavra e o que e numero da API.
    // Palavra em cinza, valor na cor do texto: o olho encontra os quatro
    // numeros de uma vez, sem ler a frase inteira. Sao a mesma dupla de cores
    // que os cards da primeira tela ja usam entre rotulo e valor.
    const int MAX_PARTES = 8;
    const char *parte[MAX_PARTES];
    bool  valor[MAX_PARTES];
    int   n = 0;

    char turnos[16], tempo[16], espera[24], custo[24];
    snprintf(turnos, sizeof(turnos), "%d", s.works.trabalhos);
    snprintf(tempo, sizeof(tempo), "%s", formatDuration(s.works.seconds).c_str());
    snprintf(espera, sizeof(espera), "%s", formatDuration(s.works.blocked).c_str());
    snprintf(custo, sizeof(custo), "%.2f", s.works.costUsd);

    parte[n] = "HOJE ";  valor[n++] = false;
    parte[n] = turnos;   valor[n++] = true;
    parte[n] = s.works.trabalhos == 1 ? " turno  " : " turnos  ";
    valor[n++] = false;
    parte[n] = tempo;    valor[n++] = true;
    const int SEM_EXTRAS = n;

    // O tempo esperando por voce so entra quando existe: um dia sem bloqueio
    // nenhum nao precisa de um "0s" para dizer isso.
    if (s.works.blocked > 0) {
        parte[n] = "  esperando ";  valor[n++] = false;
        parte[n] = espera;          valor[n++] = true;
    }
    const int SEM_CUSTO = n;
    if (s.works.hasCost && s.works.costUsd > 0) {
        parte[n] = "  US$ ";  valor[n++] = false;
        parte[n] = custo;     valor[n++] = true;
    }

    // Largura em fonte proporcional depende do texto, entao ela e MEDIDA. Do
    // mais para o menos informativo: o custo cai fora primeiro, depois o tempo
    // esperando. Escolher uma frase curta o bastante para o pior caso deixaria
    // o caso comum pobre — mesma regra do bloco de tempo no cabecalho.
    // Medida na frase INTEIRA e nao pedaco a pedaco: getTextBounds devolve a
    // caixa da tinta, entao o espaco no fim de "HOJE " nao entraria na conta e
    // a soma sairia menor do que o que sera desenhado.
    //
    // Com a fonte menor o pior caso mede 364 px contra os 452 uteis, entao esta
    // escada praticamente nao dispara mais. Ela fica porque a largura depende
    // do TEXTO, e um dia com numeros maiores do que os ja vistos volta a
    // precisar dela.
    const int UTIL = W - 28;
    const int cortes[] = {n, SEM_CUSTO, SEM_EXTRAS};
    int usar = SEM_EXTRAS;
    for (int c = 0; c < 3; c++) {
        char frase[96];
        frase[0] = '\0';
        for (int i = 0; i < cortes[c]; i++)
            strncat(frase, parte[i], sizeof(frase) - strlen(frase) - 1);
        int16_t x1, y1; uint16_t w, h;
        g->getTextBounds(frase, 0, 0, &x1, &y1, &w, &h);
        if ((int)w <= UTIL) { usar = cortes[c]; break; }
    }

    g->setCursor(14, emPe ? 452 : 312);
    for (int i = 0; i < usar; i++) {
        g->setTextColor(valor[i] ? fgColor() : MUTED);
        g->print(parte[i]);      // o cursor anda sozinho: nao ha o que medir
    }
    // OBRIGATORIO: a fonte e do canvas inteiro, e o rodape e desenhado depois
    // desta funcao. Sem voltar para a embutida, todo o resto da tela herdaria
    // esta fonte e a aritmetica de largura de 6 px por caractere passaria a
    // mentir em todo lugar.
    g->setFont();
}

// ---- Pagina de calibracao (TEMPORARIA) ----
// Tres marcas em posicoes conhecidas. Cada uma e desenhada DUAS vezes: um
// contorno pelo canvas (caminho que sabemos correto, porque toda a interface
// aparece no lugar) e um bloco solido pelo caminho do sprite. Se os dois
// caminhos concordam, os blocos caem dentro dos contornos.

// ====================================================================
//  MODO EM PE (retrato, 320x480)
// ====================================================================
//
// So a PRIMEIRA pagina existe aqui — nao ha troca de tela em pe, entao nao ha
// bolinhas de pagina, contexto por agente, Clawd grande nem nivel. A saida e o
// bicho do cabecalho: dois toques nele deitam a tela de volta.
//
// A ORDEM VERTICAL NAO E ESTETICA. A faixa barata do flush de prefixo sao as N
// primeiras linhas do PAINEL, e de pe elas viram as N primeiras linhas da TELA
// (ver display::setRetrato). Por isso o bicho do cabecalho e a turma — as duas
// coisas animadas do painel — moram nos primeiros 106 px: um envio de prefixo
// cobre os dois por ~11 ms. Deixar a turma no rodape, como ela fica deitada,
// custaria um flush inteiro (~48 ms) por quadro e ela teria que congelar.
//
// Quem mover a turma daqui para baixo mata a animacao sem perceber, porque na
// tela nada denuncia: ela continua desenhando, so fica cara.
const int R_HDR_BASE   = 44;    // base do bicho e da hora
const int R_HDR_LINHA  = 48;    // divisoria do cabecalho
const int R_TURMA_CHAO = 100;   // a turma pisa aqui
const int R_TOPO_FIM   = 106;   // fim da faixa barata (e a segunda divisoria)
const int R_MARG       = 14;
const int R_CARD_W     = PANEL_W - R_MARG * 2;    // 292
const int R_LIM_Y      = 114;
// OS DOIS LIMITES LADO A LADO, e nao empilhados.
//
// Empilhados eles custavam 146 px — 30% da tela em pe — para dizer dois
// numeros, e a lista de sessoes, que e o que muda, ficava com um vao vazio
// embaixo. Em coluna o par cabe em 98 px e devolve 48 para a lista.
//
// O que a coluna PERDE e largura: 143 px contra 292, e o rodape da coluna leva
// dois textos (o prazo e o instante do reset) em 123 px uteis. O da SEMANA e o
// apertado dos dois — "1d09h" e "Sabado (23h)" na mesma linha.
//
// O percentual continua na DejaVu dobrada (~20 px) e NAO sobe de corpo com a
// coluna mais estreita: a regra e a de sempre, o texto que manda nesta tela sao
// os nomes das sessoes (ver a calibracao por foto de 13/08).
const int R_LIM_H      = 98;
const int R_LIM_W      = 143;
// O vao minimo entre o prazo e o instante no rodape da coluna. Abaixo
// disso os dois se leem como uma palavra so, mesmo sem se tocarem.
const int GAP_RODAPE   = 6;
const int R_LIM_GAP    = 6;      // 14 + 143 + 6 + 143 + 14 = 320
const int R_SES_Y      = R_LIM_Y + R_LIM_H + 8;                 // 220
const int R_STATUS_Y   = 462;

// O alvo do gesto de girar: o canto do bicho, com folga larga. Vale nas duas
// orientacoes e em todas as paginas — o cabecalho e o mesmo em todas.
//
// O tamanho dele mora em lib/layout (`alvoIconeCabecalho`), com o porque das
// medidas e um teste que as confere contra uma foto da tela real.

// O nome digitando (a tela nova, nas duas orientacoes). Mora mais abaixo, com o
// relogio da animacao dele; devolve onde a faixa do nome termina.
int drawNomeCabecalho(Arduino_Canvas *g, const Status &s);

// A hora dos cabecalhos, em corpo 4 nas duas orientacoes. A largura dela e lida
// por quem desenha a hora e por quem mora a esquerda dela (o nome, o selo VIA,
// a folhinha): uma conta so, ou o vizinho passa a pisar no primeiro digito.
const int HORA_SZ = 4;
int larguraHora(const Clock &c) { return (int)c.hm.size() * 6 * HORA_SZ; }

// O bicho do canto do cabecalho em pe, limpo e redesenhado: ele anima, entao o
// cabecalho completo, o quadro de animacao (ui::redrawAnimacao) e a danca do reset
// (ui::redrawReset) passam todos por aqui. Sem arte, o logo.
void drawBichoCabecalho(Arduino_Canvas *g) {
    const int iw = clawd::iconW(false);
    const int ih = clawd::iconH(false);
    if (iw && ih) {
        g->fillRect(R_MARG, R_HDR_BASE - ih, iw, ih, BG);
        clawd::drawIconInto(g, R_MARG, R_HDR_BASE - ih, false);
    } else {
        drawLogo(g, R_MARG, R_HDR_BASE - logoH(2) - 4, 2, LARANJA);
    }
}

// Quem ocupa o canto esquerdo do cabecalho em pe. E a unica parte do cabecalho
// que muda de pagina para pagina; a hora, o selo e a divisoria sao os mesmos.
enum class Canto { Bicho, Clima, Nome };

void drawCantoRetrato(Arduino_Canvas *g, const Status &s, Canto canto) {
    // Na pagina do Clawd em pe o canto e do CLIMA — deitado ele ja mora no
    // cabecalho dessa pagina, e em pe o unico lugar dele e o slot do bicho.
    if (canto == Canto::Clima && clawd::climaW())
        clawd::drawClimaInto(g, R_MARG, R_HDR_BASE - clawd::climaH());
    else if (canto == Canto::Nome)
        drawNomeCabecalho(g, s);
    else
        drawBichoCabecalho(g);
}

// O CABECALHO DE TODAS AS TELAS EM PE: o canto (bicho, clima ou o nome da tela
// nova) e a hora, na mesma linha.
//
// O nome e a temperatura saem a pedido nas paginas com o bicho no canto, e o
// resultado e
// melhor do que uma traducao do cabecalho deitado: sem eles a hora cabe em
// corpo 4, que e o tamanho que se le do outro lado da sala. O nome tambem nao
// faz falta como marca — o bicho ja e a marca, e agora ele e tambem o unico
// controle desta tela. A tela nova e a excecao: la o canto e do nome.
void drawHeaderRetrato(Arduino_Canvas *g, const Status &s, int staleSeconds,
                       Canto canto = Canto::Bicho) {
    drawCantoRetrato(g, s, canto);

    if (s.clock.known) {
        // Corpo 4, depois de rodar por 5, 4, 3 e 4 de novo na placa.
        //
        // O 5 (40 px) dominava o bicho ao lado, que tem 36 e e a marca do
        // painel. O 3 conviveu bem ate a tela inteira crescer um degrau — ai o
        // relogio ficou o menor elemento do topo. O 4 (32) e o ponto em que
        // ele acompanha sem passar do bicho.
        g->setTextColor(fgColor());
        g->setTextSize(HORA_SZ);
        // Centrado na ALTURA do cabecalho (0..48), e nao apoiado na base do
        // bicho: apoiado, sobrava todo o respiro em cima e o relogio parecia
        // escorregando para a divisoria.
        g->setCursor(PANEL_W - R_MARG - larguraHora(s.clock),
                     (R_HDR_LINHA - 8 * HORA_SZ) / 2);
        g->print(s.clock.hm.c_str());
    }

    if (s.viaSlave) {
        // A esquerda do relogio, centrado na faixa: procedencia ao lado da
        // informacao que ela qualifica.
        const int rw = s.clock.known ? larguraHora(s.clock) + 10 : 0;
        const int sw = larguraSeloVia(s.tag);
        drawSeloVia(g, PANEL_W - R_MARG - rw - sw, (R_HDR_LINHA - 16) / 2, s.tag);
    }

    g->drawFastHLine(R_MARG, R_HDR_LINHA, R_CARD_W,
                     staleSeconds > 0 ? C_YELL : TRACK);
}

// Um limite (5 HORAS / SEMANA) numa faixa larga e baixa.
//
// Mesmos campos do card deitado — titulo, percentual, barra, prazo e o instante
// absoluto —, so que deitados em vez de empilhados: em pe o card tem 292 px de
// largura, mais do que o dobro dos 141 de la, e o que falta e altura. O
// percentual cai de corpo 4 para 3 e e o unico preco desta forma.
// A HORA do reset, em 24h, a partir do relogio de agora e do prazo em segundos.
// Vazia quando falta um dos dois.
//
// A soma tem DUAS fontes de ruido de um minuto cada: o relogio da placa perde
// os segundos do minuto corrente, e o prazo chega envelhecido pela latencia do
// poll. Arredondar so ao minuto deixava o resultado oscilando entre 22:59 e
// 23:00 conforme o instante do fetch. Os resets caem em hora redonda, entao o
// total arredonda ao multiplo de CINCO minutos mais proximo — o ruido morre e
// um reset quebrado ainda apareceria certo.
std::string horaDoReset(const Metric &m, const Clock *rel) {
    if (!rel || m.resetsIn <= 0) return "";
    return horaDaquiA(*rel, m.resetsIn);
}

void drawColunaLimite(Arduino_Canvas *g, int x, int y, int w, int h,
                      const char *titulo, const Metric &m, int janelaSeg = 0,
                      const Clock *rel = nullptr) {
    g->fillRoundRect(x, y, w, h, 8, CARD);

    // A coluna inteira fala em DejaVu, em dois tamanhos: titulo e rodape na
    // natural (~10 px) e o percentual dobrado (~20). E o meio-termo que a grade
    // nao tem — o corpo 2 sumia ao lado da barra, e o corpo 3 brigava com os
    // nomes das sessoes, que sao o texto mais importante da tela.
    //
    // Empilhado, e nao deitado como na faixa larga: o titulo abre a coluna, o
    // percentual e a linha grande logo abaixo, a barra separa, e o rodape leva
    // o prazo e o instante em cada ponta.
    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(x + 8, y + 22);
    g->print(titulo);

    const std::string pct = pctText(m);
    // Lembranca sai ESMAECIDA, como o dado velho do resto do painel: o numero
    // continua valendo, mas nao pode se apresentar como leitura de agora.
    g->setTextColor(m.known && !m.memoria ? fgColor() : MUTED);
    g->setTextSize(2);
    int16_t x1, y1; uint16_t tw, th;
    g->getTextBounds(pct.c_str(), 0, 0, &x1, &y1, &tw, &th);
    g->setCursor(x + w - 8 - (int)tw, y + 46);
    g->print(pct.c_str());
    g->setTextSize(1);

    g->setFont();
    drawBar(g, x + 8, y + 56, w - 16, 8, m, janelaSeg);
    g->setFont(&DejaVuSans7pt7b);

    // Prazo e instante na MESMA linha, um em cada ponta — SO os valores. A
    // linha respira 14 px abaixo da barra, e nao 7: colada, ela se lia como
    // legenda da barra em vez de rodape do cartao, e os dois numeros do reset
    // nao pertencem a barra — pertencem a janela inteira. O
    // "reseta em" saiu: com um prazo em cada coluna e o instante ao lado, o
    // rotulo nao desambiguava nada, so gastava a largura, que aqui e o que
    // falta. A fonte e proporcional, entao a ponta direita alinha por medida.
    g->setTextColor(MUTED);
    const std::string prazo = m.known && !m.resets.empty() ? m.resets : "-";
    uint16_t pw, ph;
    g->getTextBounds(prazo.c_str(), 0, 0, &x1, &y1, &pw, &ph);
    g->setCursor(x + 8, y + 86);
    g->print(prazo.c_str());

    if (m.known && !m.at.empty() && m.at != "-") {
        // Da data por extenso, so o DIA DA SEMANA: "15/08/2026 (Sabado)" vira
        // "Sabado". O prazo ao lado ja diz quando em dias e horas, e para
        // decidir se da para esperar o que importa e "cai no sabado" — a data
        // completa mora na tela deitada. O instante sem parenteses ("6:00am")
        // passa reto.
        std::string at = m.at;
        const size_t abre = at.find('(');
        if (abre != std::string::npos) {
            const size_t fecha = at.find(')', abre);
            if (fecha != std::string::npos && fecha > abre + 1)
                at = at.substr(abre + 1, fecha - abre - 1);

            // A API nao manda relogio para a semana — so data. A hora sai da
            // conta com o relogio da placa.
            const std::string hora = horaDoReset(m, rel);
            if (!hora.empty()) at += " (" + hora + ")";
        }
        // CASCATA DE CORTE, e nao um texto fixo: em 123 px uteis a SEMANA
        // estourou na placa — "1d09h" e "Sabado (23h)" mediram 135 juntos e o
        // prazo entrou por cima do dia. A SESSAO ("1h01m" e "2:40pm", 81 px)
        // nunca chega perto, entao encurtar os dois seria pagar um preco que so
        // uma das colunas deve.
        //
        // A ordem sacrifica o que menos custa: primeiro o dia por extenso vira
        // as tres letras de sempre (Sab, Dom, Seg...), que ninguem le
        // diferente; so depois cai a hora entre parenteses, que e informacao
        // de verdade. A medida e a REAL (getTextBounds), porque a DejaVu e
        // proporcional e contar caractere aqui mentiria.
        //
        // A MARGEM DA COLUNA E 8 E NAO 12 POR CAUSA DESTA LINHA. Somando o
        // xAdvance da DejaVuSans7pt7b para as 28.224 combinacoes possiveis de
        // prazo (0d00h..6d23h) e instante em hora redonda (Seg..Dom, 0h..23h):
        // com margem 12 a hora cai em 2.352 delas (8%), e com 8 nao cai em
        // nenhuma — a folga minima e de 1 px, no par "0d00h" com "Dom (10h)".
        // Reset em hora quebrada ("Dom (23:45h)") nunca cabe e sempre degrada
        // para so o dia; e o caso raro, e o dia e o que se le mesmo.
        const int xFim  = x + w - 8;
        const int xPraz = x + 8 + (int)pw;    // onde o prazo termina
        g->getTextBounds(at.c_str(), 0, 0, &x1, &y1, &tw, &th);
        if (xFim - (int)tw < xPraz + GAP_RODAPE && at.size() > 3) {
            const size_t esp = at.find(' ');
            const std::string resto = esp == std::string::npos
                                          ? std::string()
                                          : at.substr(esp);
            at = at.substr(0, 3) + resto;
            g->getTextBounds(at.c_str(), 0, 0, &x1, &y1, &tw, &th);
        }
        if (xFim - (int)tw < xPraz + GAP_RODAPE) {
            const size_t esp = at.find(' ');
            if (esp != std::string::npos) at = at.substr(0, esp);
            g->getTextBounds(at.c_str(), 0, 0, &x1, &y1, &tw, &th);
        }
        g->setCursor(xFim - (int)tw, y + 86);
        g->print(at.c_str());
    }
    g->setFont();
}

// A FAIXA DE ESTADO na borda esquerda de um cartao arredondado.
//
// Um `fillRect` reto aqui era o defeito visivel: o cartao curva no canto e a
// faixa nao, entao ela sobrava para fora em cima e embaixo e o cartao inteiro
// lia como quadrado — justo do lado onde mora a unica cor forte da linha.
//
// A borda esquerda de um retangulo de canto redondo, na linha `i`, esta a
// `r - sqrt(r^2 - dy^2)` pixels de x, onde `dy` e a distancia daquela linha ao
// centro do arco. Fora dos arcos o deslocamento e zero e a faixa e reta, que e
// a maior parte da altura.
void drawFaixaEstado(Arduino_Canvas *g, int x, int y, int w, int h, int r,
                     uint16_t cor) {
    for (int i = 0; i < h; i++) {
        int dy = -1;
        if (i < r)          dy = r - 1 - i;
        else if (i >= h - r) dy = i - (h - r);
        int dx = 0;
        if (dy >= 0) {
            const float dentro = (float)(r * r - dy * dy);
            dx = r - (int)(dentro > 0 ? sqrtf(dentro) + 0.5f : 0);
            if (dx < 0) dx = 0;
        }
        g->drawFastHLine(x + dx, y + i, w, cor);
    }
}

// Um contador de linhas em no maximo CINCO caracteres, sinal incluso: "+999k".
void contadorCurto(char *buf, size_t cap, char sinal, int v) {
    if (v < 0) v = 0;
    if (v < 1000)        snprintf(buf, cap, "%c%d", sinal, v);
    else if (v < 10000)  snprintf(buf, cap, "%c%d.%dk", sinal, v / 1000,
                                  (v % 1000) / 100);
    else                 snprintf(buf, cap, "%c%dk", sinal, v / 1000);
}

// A turma EM PE, na faixa do topo, limpa e redesenhada, com a divisoria de
// baixo. O desenho completo de toda pagina e o quadro de animacao
// (ui::redrawAnimacao) passam os dois por aqui. `comCentro` e a tela nova, onde o
// bicho do cabecalho desce para o meio da fileira.
void drawTurmaRetrato(Arduino_Canvas *g, bool comCentro) {
    // A turma se espalha pelos 292 px do card, em quatro fatias iguais, e nao
    // na fileira compacta de larguras variaveis. Medido na placa antes: os vaos
    // entre os quatro eram 47, 45 e 27 px — o ultimo colava no penultimo e
    // sobravam 39 px vazios na direita contra 18 na esquerda. Cada slot mede o
    // maior sprite que ele pode mostrar, entao o espaco visual entre dois
    // bichos era "vao fixo + sobra de um + sobra do outro", que nao e constante.
    //
    // Em pe isto e de graca: a faixa da turma mora dentro do prefixo de LINHAS
    // (ver drawRetrato), e alargar na horizontal nao muda quantas linhas o flush
    // envia. Deitado seria caro, e por isso la a fileira continua compacta.
    const int cw = clawd::crewW(R_CARD_W);
    // A caixa com o CENTRO na conta: o bicho do cabecalho pode ser mais baixo
    // ou mais alto que o trio. Limpar so o trio deixaria resto dele.
    const int ch = comCentro ? clawd::crewComCentroH() : clawd::crewH();
    if (cw && ch) g->fillRect(R_MARG, R_TURMA_CHAO - ch, cw, ch, BG);
    const bool desenhou =
        cw && (comCentro ? clawd::drawCrewComCentroInto(g, R_MARG, R_TURMA_CHAO,
                                                        R_CARD_W)
                         : clawd::drawCrewInto(g, R_MARG, R_TURMA_CHAO,
                                               R_CARD_W));
    if (!desenhou)
        drawLogo(g, R_MARG, R_TURMA_CHAO - logoH(3) - 4, 3,
                 g_stale ? MUTED : LARANJA);
    g->drawFastHLine(R_MARG, R_TOPO_FIM, R_CARD_W, TRACK);
}

// O rodape EM PE de toda pagina: as bolinhas de pagina no meio e a idade do
// dado na direita, na mesma linha.
void drawRodapeRetrato(Arduino_Canvas *g, const Status &s, int page,
                       int staleSeconds) {
    for (int i = 0; i < ui::paginas(); i++) {
        const int cx = PANEL_W / 2 - (ui::paginas() - 1) * 10 + i * 20;
        if (i == page) g->fillCircle(cx, R_STATUS_Y + 4, 4, fgColor());
        else           g->drawCircle(cx, R_STATUS_Y + 4, 3, TRACK);
    }

    // O mesmo texto do rodape deitado, e agora literalmente o mesmo codigo (ver
    // lib/metrics/view_model.h). `true` liga o ramo do master fora, que so
    // existe aqui: em pe ha largura para ele, e o rodape nao divide espaco com a
    // fileira de bichos.
    std::string txt = textoVetustez(s, staleSeconds, g_motivo, true);

    // O aviso de cartao ausente saiu daqui tambem. Ver o comentario longo no
    // rodape deitado: com os sprites na flash, cartao fora deixou de degradar a
    // tela, e o aviso virou alarme falso.
    g->setTextColor((staleSeconds > 0 || s.hooksEngine || s.viaSlave)
                        ? C_YELL : MUTED);
    g->setTextSize(1);
    g->setCursor(PANEL_W - R_MARG - (int)txt.size() * 6, R_STATUS_Y);
    g->print(txt.c_str());

    // Na ponta OPOSTA, quando os limites sao lembranca: de um lado quando eles
    // foram lidos, do outro quando o payload chegou. Ver `textoSincronia`.
    //
    // As bolinhas de pagina ficam no meio e nao entram nesta conta: a margem
    // esquerda vai ate a primeira delas com folga de sobra para dez caracteres.
    const std::string sync = textoSincronia(s);
    if (!sync.empty()) {
        g->setTextColor(MUTED);
        g->setCursor(R_MARG, R_STATUS_Y);
        g->print(sync.c_str());
    }
}

// A tela do Token: um limite estourou, e abaixo do cabecalho fica so ele e os
// dois prazos. O cabecalho continua o de sempre — e o unico pedaco que segue
// recebendo o mundo. A turma NAO aparece: a tela e do Token.
// A tela do RESET: uma janela de limite acabou de liberar. Mesmo molde da do
// Token — cabecalho vivo, o bicho tomando o resto — e de proposito: sao os dois
// extremos da mesma noticia, e reconhecer a forma vale mais que variar.
// O teto da caixa do bicho. Constante, e nao numero solto, porque ela e lida
// em dois lugares: o desenho completo daqui e o quadro de animacao do
// `redrawReset`, que desenha exatamente a mesma area. A ALTURA da caixa vem do
// arquivo — cada personagem do rodizio tem a sua.
//
// 54 e nao 78: cada quadro envia um prefixo que vai do topo ao PE do bicho, e
// as 24 linhas de respiro que sobravam acima dele custavam 2,4 ms por quadro —
// pagos 14 vezes por segundo para nao mostrar nada. Ele encosta na divisoria do
// cabecalho e o recado ganha o respiro embaixo, que e onde ele estava faltando.
const int R_RESET_Y = 54;

void drawTelaReset(Arduino_Canvas *g, const Status &s, int staleSeconds,
                   const char *qual) {
    g->fillScreen(BG);
    drawHeaderRetrato(g, s, staleSeconds);

    const int tw = clawd::resetW();
    clawd::drawResetInto(g, (PANEL_W - tw) / 2, R_RESET_Y);

    // O recado em duas linhas, centradas: o que aconteceu e o convite.
    //
    // `qual` chega em caixa alta ("SESSAO", "SEMANA") porque e assim que as
    // faixas de limite o escrevem; aqui a linha e uma frase, entao so a
    // primeira letra fica. Sem acento: as duas fontes do painel cobrem ASCII e
    // nada mais (ver DejaVuSans7pt7b.h, 0x20..0x7E).
    char buf[40];
    snprintf(buf, sizeof(buf), "%s reiniciada", qual);
    for (char *p = buf + 1; *p && *p != ' '; p++) *p = (char)tolower(*p);
    g->setTextSize(2);
    g->setTextColor(fgColor());
    g->setCursor((PANEL_W - (int)strlen(buf) * 12) / 2, PANEL_H - 74);
    g->print(buf);

    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(MUTED);
    const char *sub = "Vamos gastar tokens";
    int16_t x1, y1; uint16_t sw, sh;
    g->getTextBounds(sub, 0, 0, &x1, &y1, &sw, &sh);
    g->setCursor((PANEL_W - (int)sw) / 2, PANEL_H - 44);
    g->print(sub);
    g->setFont();
}

// O molde das duas telas de bicho em tela cheia: cabecalho vivo, o bicho
// ocupando o resto e os dois prazos miudos no rodape.
//
// Ele nasceu como o corpo da tela do Token e virou molde quando a tela de
// servidor fora apareceu. As duas sao a MESMA tela com outro recado na camisa,
// e reconhecer a forma vale mais do que variar: quem ja aprendeu que o duplo
// toque devolve o painel nao precisa aprender de novo.
// O chao do bicho: onde comeca o recado da tela de servidor fora. Serve de
// limite para centrar quem e menor que a area — sem isso o Clawd dormindo
// (169 px) ficava colado no cabecalho, com 139 px de vazio ate o texto.
const int R_BICHO_TETO = 64;
const int R_BICHO_CHAO = PANEL_H - 108;

void drawTelaBicho(Arduino_Canvas *g, const Status &s, int staleSeconds,
                   int larg, int alt,
                   bool (*desenhar)(Arduino_Canvas *, int, int, int, int)) {
    g->fillScreen(BG);
    drawHeaderRetrato(g, s, staleSeconds);

    // Centrado na faixa, com piso no teto: o Token tem 336 px de altura e nao
    // cabe nela, entao para ele a conta da negativo e vale o 64 de sempre.
    const int folga = (R_BICHO_CHAO - R_BICHO_TETO - alt) / 2;
    desenhar(g, (PANEL_W - larg) / 2, R_BICHO_TETO + (folga > 0 ? folga : 0),
             1, 1);

    // Os dois prazos no rodape, MIUDOS de proposito: a tela e do bicho, e os
    // numeros so precisam estar la para quem procurar. Rotulo no corpo 1 da
    // grade, valor na DejaVu natural.
    const char *sess = s.session.known && !s.session.resets.empty()
                           ? s.session.resets.c_str() : "-";
    const char *sem  = s.week.known && !s.week.resets.empty()
                           ? s.week.resets.c_str() : "-";
    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(52, PANEL_H - 28);
    g->print("SESSAO");
    g->setCursor(180, PANEL_H - 28);
    g->print("SEMANA");
    g->setFont(&DejaVuSans7pt7b);
    g->setTextColor(fgColor());
    g->setCursor(52 + 6 * 6 + 8, PANEL_H - 20);
    g->print(sess);
    g->setCursor(180 + 6 * 6 + 8, PANEL_H - 20);
    g->print(sem);
    g->setFont();
}

void drawTelaToken(Arduino_Canvas *g, const Status &s, int staleSeconds) {
    if (!display::retrato()) {
        // Sem recado ao lado: o "acabaram os tokens" esta PINTADO na camisa do
        // bicho (ver tools/build_token_offline.py), e repeti-lo em texto seria
        // dizer duas vezes o que a arte ja diz.
        int cw, ch;
        ui::caixaBichoDeitado(cw, ch);
        const Escala e = escalaParaCaber(clawd::tokenW(), clawd::tokenH(), cw, ch);
        ui::drawTelaBichoDeitado(g, s, staleSeconds,
                                 clawd::tokenW(e.num, e.den),
                                 clawd::tokenH(e.num, e.den), e.num, e.den,
                                 clawd::drawTokenInto, nullptr, nullptr);
        return;
    }
    drawTelaBicho(g, s, staleSeconds, clawd::tokenW(), clawd::tokenH(),
                  clawd::drawTokenInto);
}

// A tela de SERVIDOR FORA. Os prazos do rodape continuam la e continuam certos:
// eles nao vem mais do payload, sao contados pela placa a partir do ultimo valor
// bom (ver lib/metrics/relogio.h). O cabecalho ja diz ha quanto tempo o dado e
// velho, entao a tela nao repete o numero — quem quer a idade tem ela em cima.
void drawTelaOffline(Arduino_Canvas *g, const Status &s, int staleSeconds) {
    // O bicho e o mesmo nos dois motivos de dormir; o que muda e a linha miuda.
    // Sem ela, "sem contato com o servidor" e "nenhuma sessao ativa" virariam a
    // mesma tela — e sao problemas diferentes, um de rede e outro de ninguem
    // estar trabalhando.
    const char *sub = semSessao(s) ? "nenhuma sessao ativa"
                                   : "sem contato com o servidor";

    if (!display::retrato()) {
        int cw, ch;
        ui::caixaBichoDeitado(cw, ch);
        const Escala e =
            escalaParaCaber(clawd::offlineW(), clawd::offlineH(), cw, ch);
        ui::drawTelaBichoDeitado(g, s, staleSeconds,
                                 clawd::offlineW(e.num, e.den),
                                 clawd::offlineH(e.num, e.den), e.num, e.den,
                                 clawd::drawOfflineInto, "CLAUDE OFFLINE", sub);
        return;
    }

    drawTelaBicho(g, s, staleSeconds, clawd::offlineW(), clawd::offlineH(),
                  clawd::drawOfflineInto);

    // O recado, que ate aqui vinha PINTADO na camisa do bicho (ver
    // tools/build_token_offline.py). O sprite novo e o Clawd DORMINDO, e quem
    // dorme nao veste cartaz: a frase sai da arte e vira texto, abaixo dele.
    //
    // Corpo 3 na grade de 6x8: "CLAUDE OFFLINE" mede 14*18 = 252 px e sobra
    // margem de 34 px de cada lado. Vale para esta frase — uma maior nao cabe,
    // e por isso a largura entra na conta em vez de um X fixo.
    const char *frase = "CLAUDE OFFLINE";
    g->setTextSize(3);
    g->setTextColor(fgColor());
    g->setCursor((PANEL_W - (int)strlen(frase) * 18) / 2, PANEL_H - 108);
    g->print(frase);

    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(MUTED);
    int16_t x1, y1; uint16_t sw, sh;
    g->getTextBounds(sub, 0, 0, &x1, &y1, &sw, &sh);
    g->setCursor((PANEL_W - (int)sw) / 2, PANEL_H - 68);
    g->print(sub);
    g->setFont();
}

// ---- Pagina de contexto, em pe ----
// O que deitado e coluna lateral vira lista embaixo: o menu de agentes fala a
// mesma lingua do card AGENTS da primeira tela, e o toque seleciona. Os botoes
// de TERMINAL e LIMPAR, que deitado vivem em cantos diferentes, ficam lado a
// lado — mesma fileira, mesmo peso.
// Os botoes viraram PILULAS na linha do estado: ali havia 200 px vazios, e
// deixa-los no fim do bloco do agente faz a leitura virar "quem e, como esta, o
// que fazer". A altura de 18 px cabe na linha de texto sem empurrar nada.
//
// A TURMA MORA NO TOPO, no lugar exato da tela inicial (R_TURMA_CHAO), e nao
// entre os cards como ficou na primeira versao desta pagina.
//
// Foi uma troca de layout por CADENCIA. Entre os cards ela caia fora da faixa
// barata do flush, que em pe e o topo (ver drawRetrato): cada quadro pedia um
// flush inteiro (~48 ms), e a trava que segurava esse custo a deixava em ~3
// quadros por segundo contra os 10 da P0. Na tela isso nao leu como economia,
// leu como bicho travado ao lado dos que se mexem.
//
// O preco foi vertical: o conteudo desce 62 px para caber embaixo da faixa do
// topo, e o card do agente devolve 12 px nos respiros internos — sem isso a
// lista perderia a quarta linha.
// A ordem das pilulas e por ESTABILIDADE, nao por importancia: o TERMINAL fica
// colado na margem direita porque ele e o que sempre existe; o LIMPAR aparece e
// some conforme o contexto cruza os 50%, e some para a ESQUERDA, sem arrastar o
// vizinho. Ao contrario, o TERMINAL dancaria de lugar a cada compactacao.
const int R1_PIL_Y  = 286, R1_PIL_H = 18;
const int R1_PIL_TERM = 58, R1_PIL_LIMPAR = 60;
// Dois cards, como na tela inicial: um do agente (ate as pilulas) e outro da
// lista. Os dois comecam abaixo de R_TOPO_FIM, que e da turma.
const int R1_C1_Y = 114, R1_C1_H = 198;        // 114..312
const int R1_PAD  = 12;
const int R1_C2_Y = 322, R1_C2_H = 130;        // 322..452
// O respiro entre o titulo e a primeira linha: 26 px contra os 18 do card de
// sessoes da tela inicial, porque aqui as linhas sao mais altas.
const int R1_LST_Y0 = R1_C2_Y + 26, R1_LST_PASSO = 26, R1_LST_MAX = 4;

// Corta o texto na largura util da grade (6 px por caractere no corpo 1),
// marcando o corte com "~" — o mesmo sinal que drawRow usa na paisagem.
std::string cortar(const std::string &txt, int largura, int tam) {
    const int cabe = largura / (6 * tam);
    if (cabe <= 0) return "";
    if ((int)txt.size() <= cabe) return txt;
    return txt.substr(0, cabe - 1) + "~";
}

void drawPageContextRetrato(Arduino_Canvas *g, const Status &s, int selected,
                            bool botaoArmado, int opcaoArmada) {
    if (s.agents.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(20, 200);
        g->print("nenhum agente ativo");
        return;
    }
    const Agent &a = s.agents[selected];

    g->fillRoundRect(R_MARG, R1_C1_Y, R_CARD_W, R1_C1_H, 10, CARD);

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(R_MARG + R1_PAD, R1_C1_Y + 10);
    char rotCtx[32];
    snprintf(rotCtx, sizeof(rotCtx), "CONTEXT  (%d de %d)", selected + 1,
             (int)s.agents.size());
    g->print(rotCtx);

    // A TAG da maquina do agente selecionado, logo depois do rotulo. Esta
    // pagina fala de UM agente, e sem ela a unica tela que dizia de qual PC ele
    // vinha era a inicial — o mesmo chip, com a mesma cor por maquina.
    //
    // O limite e o rotulo do reset da sessao, que mora na outra ponta desta
    // linha: nao cabendo, o chip some em vez de escrever por cima dele.
    // y+7 e nao y+10: o texto do chip e desenhado 3 px abaixo da borda dele,
    // entao a linha de base bate com a do rotulo ao lado.
    drawChip(g, R_MARG + R1_PAD + (int)strlen(rotCtx) * 6 + 8, R1_C1_Y + 7,
             tagDe(a.tag), corDaTag(a.origem),
             PANEL_W - R_MARG - R1_PAD - 16 * 6 - 8);

    Metric m;
    m.pct   = a.contextPct;
    m.level = a.level;
    m.known = a.hasContext;

    // Centrado no vao entre o rotulo (que acaba 8 px abaixo do topo do card) e
    // a barra: 40 px de texto no corpo 5, sobrando 10 de cada lado. Encostado
    // no rotulo ele deixava todo o respiro embaixo.
    g->setTextColor(a.hasContext ? fgColor() : MUTED);
    g->setTextSize(5);
    g->setCursor(R_MARG + R1_PAD, R1_C1_Y + 26);
    g->print(pctText(m).c_str());

    // ---- O reset da SESSAO, no vazio a direita do numero grande ----
    // Sao 200 px que o percentual nao usa. O dado e de outra natureza — o
    // numero grande e o contexto do AGENTE, este e o limite da CONTA — e por
    // isso ele mora numa coluna propria em vez de virar mais uma linha de
    // rotulo/valor: ficaria lido como atributo do agente.
    //
    // A cor segue o nivel da sessao, a mesma das barras da tela inicial: o
    // mesmo dado nao pode falar duas linguas em telas diferentes.
    if (s.session.known && !s.session.resets.empty()) {
        const char *rot = "SESSAO RESETA EM";
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(PANEL_W - R_MARG - R1_PAD - (int)strlen(rot) * 6,
                     R1_C1_Y + 10);
        g->print(rot);

        g->setFont(&DejaVuSans7pt7b);
        int16_t rx1, ry1; uint16_t rw, rh;
        g->getTextBounds(s.session.resets.c_str(), 0, 0, &rx1, &ry1, &rw, &rh);
        g->setTextColor(colorOf(s.session.level));
        g->setCursor(PANEL_W - R_MARG - R1_PAD - (int)rw, R1_C1_Y + 40);
        g->print(s.session.resets.c_str());
        g->setFont();

        const std::string hora = horaDoReset(s.session, &s.clock);
        if (!hora.empty()) {
            const std::string as = "as " + hora;
            g->setTextColor(MUTED);
            g->setTextSize(1);
            g->setCursor(PANEL_W - R_MARG - R1_PAD - (int)as.size() * 6,
                         R1_C1_Y + 50);
            g->print(as.c_str());
        }
    }

    drawBar(g, R_MARG + R1_PAD, R1_C1_Y + 76, R_CARD_W - R1_PAD * 2, 12, m);

    // Repo e branch na mesma linha, um em cada ponta; modelo na linha de baixo
    // com a largura toda — "Opus 5 (1M) XH" nao cabe dividindo com ninguem.
    // Repo e branch dividem a linha, e os dois podem ser longos
    // ("kubernetes-indexacao-sosdocs" na esquerda, "master" na direita). Cada
    // um leva METADE da largura util, com o corte por medida — sem isso os
    // dois escreviam por cima um do outro no meio da linha.
    //
    // Os tres blocos de rotulo/valor (28 px cada) andam de 38 em 38 e nao de 42
    // como antes: sao os 12 px que a subida da turma cobrou do card. O respiro
    // que sobra entre eles e de 10 px, e nenhum bloco encosta no vizinho.
    const int meiaCol = (R_CARD_W - R1_PAD * 2 - 8) / 2;
    rotuloValor(g, R_MARG + R1_PAD, R1_C1_Y + 96, "REPO",
                cortar(a.repo.empty() ? "-" : a.repo, meiaCol, 2).c_str(),
                2, false);
    rotuloValor(g, PANEL_W - R_MARG - R1_PAD, R1_C1_Y + 96, "BRANCH",
                cortar(a.branch.empty() ? "-" : a.branch, meiaCol, 2).c_str(),
                2, true);
    std::string modelo = a.model.empty() ? "-" : a.model;
    if (!a.effort.empty()) modelo += " " + a.effort;
    rotuloValor(g, R_MARG + R1_PAD, R1_C1_Y + 134, "MODELO",
                cortar(modelo, R_CARD_W - R1_PAD * 2, 2).c_str(), 2, false);

    const char *txt = nullptr;
    uint16_t    cor = MUTED;
    switch (a.state) {
        case AgentState::Blocked: txt = "BLOQUEADO - esperando voce"; cor = C_RED; break;
        case AgentState::Idle:    txt = "turno encerrado"; cor = MUTED;   break;
        case AgentState::Working: txt = "trabalhando";     cor = LARANJA; break;
        case AgentState::Unknown:
            if (a.stale) { txt = "sem publicar"; cor = C_YELL; }
            break;
    }
    if (txt) {
        g->setTextColor(cor);
        g->setTextSize(1);
        g->setCursor(R_MARG + R1_PAD, R1_PIL_Y + 4);
        if (a.state == AgentState::Unknown)
            g->printf("%s %s", txt, formatAge(a.age).c_str());
        else
            g->print(txt);
    }

    // As pilulas, na ponta direita da linha do estado. Cada uma so quando
    // existe — regra dos botoes deitados: controle invisivel nao responde ao
    // toque, e a area sensivel vale o que o desenho vale (ver os hit-tests).
    if (terminalVisivel(s, selected)) {
        const int px = PANEL_W - R_MARG - R1_PAD - R1_PIL_TERM;
        g->drawRoundRect(px, R1_PIL_Y, R1_PIL_TERM, R1_PIL_H, R1_PIL_H / 2, TRACK);
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(px + (R1_PIL_TERM - 4 * 6) / 2, R1_PIL_Y + 5);
        g->print("TERM");
    }
    if (botaoVisivel(s, selected)) {
        const int px = PANEL_W - R_MARG - R1_PAD - R1_PIL_TERM - 6 - R1_PIL_LIMPAR;
        const uint16_t cor2 = botaoArmado ? C_YELL : TRACK;
        g->drawRoundRect(px, R1_PIL_Y, R1_PIL_LIMPAR, R1_PIL_H, R1_PIL_H / 2, cor2);
        const char *rot = botaoArmado ? "CONFIRMA?" : "LIMPAR";
        const int lw = (int)strlen(rot) * 6;
        g->setTextColor(botaoArmado ? C_YELL : MUTED);
        g->setTextSize(1);
        g->setCursor(px + (R1_PIL_LIMPAR - lw) / 2, R1_PIL_Y + 5);
        g->print(rot);
    }

    // A lista, na lingua do card AGENTS da primeira tela. O toque seleciona.
    // A turma nao e desenhada aqui: quem a poe no topo e drawStatus, com a
    // mesma chamada da tela inicial.
    g->fillRoundRect(R_MARG, R1_C2_Y, R_CARD_W, R1_C2_H, 10, CARD);
    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(R_MARG + R1_PAD, R1_C2_Y + 10);
    g->print("AGENTS");

    const int n = (int)s.agents.size() < R1_LST_MAX ? (int)s.agents.size()
                                                    : R1_LST_MAX;
    for (int i = 0; i < n; i++) {
        const Agent &ag = s.agents[i];
        const int ly = R1_LST_Y0 + i * R1_LST_PASSO;
        // Dentro de um card, destacar com a cor do card nao destaca nada: a
        // faixa do selecionado e um tom ACIMA dele.
        drawNovoLinha(g, ag.novo, R_MARG + 4, ly - 2, R_CARD_W - 8,
                      R1_LST_PASSO - 2);
        drawNovoLinha(g, ag.novo, R_MARG + 4, ly - 2, R_CARD_W - 8,
                      R1_LST_PASSO - 2);
        if (i == selected)
            g->fillRoundRect(R_MARG + 4, ly - 2, R_CARD_W - 8,
                             R1_LST_PASSO - 2, 6, misturar(CARD, FG, 5, 48));
        // A linha fala a mesma lingua do card AGENTS da tela inicial: bolinha,
        // nome, chip e a barrinha de contexto. Sem o chip de ESFORCO — aqui o
        // agente selecionado ja mostra modelo e esforco no bloco de cima, e
        // repetir os dois na lista so gastaria a largura que a barra quer.
        //
        // O percentual fica no FIM da linha, depois da barra: e o numero exato
        // do que a barra desenha por cima, e ler os dois na mesma ordem em que
        // aparecem na tela inicial evita ter que reaprender a linha.
        const int pctW = 4 * 6;                    // "100%"
        const int barW = 34;
        const int pctX = PANEL_W - R_MARG - R1_PAD - pctW;
        const int barX = pctX - 6 - barW;

        drawEstadoDot(g, R_MARG + 20, ly + 9, ag.state, ag.done);

        // Nome cortado por MEDIDA ate a coluna do chip: proporcional nao tem
        // largura fixa, e contar caracteres deixaria uns curtos e outros
        // invadindo o vizinho.
        const int chipX = R_MARG + 128;
        g->setFont(&DejaVuSans7pt7b);
        g->setTextSize(1);
        g->setTextColor(fgColor());
        std::string nome = ag.repo;
        int16_t nx1, ny1; uint16_t nw, nh;
        while (!nome.empty()) {
            g->getTextBounds(nome.c_str(), 0, 0, &nx1, &ny1, &nw, &nh);
            if ((int)nw <= chipX - (R_MARG + 32) - 6) break;
            nome.pop_back();
        }
        g->setCursor(R_MARG + 32, ly + 14);
        g->print(nome.c_str());
        g->setFont();

        // A TAG da maquina abre a coluna de chips, como na lista da tela
        // inicial: a mesma linha, na mesma ordem, com a mesma cor por maquina.
        // Em cascata — nao cabendo os dois, o modelo e que cai, porque de qual
        // PC vem a sessao e o que esta lista nao diz de outro jeito.
        int cx = chipX;
        const int cwo = drawChip(g, cx, ly + 5, tagDe(ag.tag),
                                 corDaTag(ag.origem), barX - 6);
        if (cwo) cx += cwo + 4;
        drawChip(g, cx, ly + 5, ag.model, fgColor(), barX - 6);

        // A barrinha existe sempre; o preenchimento, so com contexto conhecido.
        g->drawFastHLine(barX, ly + 12, barW, TRACK);
        if (ag.hasContext && ag.contextPct > 0) {
            int fill = barW * ag.contextPct / 100;
            if (fill < 2) fill = 2;
            g->drawFastHLine(barX, ly + 12, fill,
                             g_stale ? MUTED : colorOf(ag.level));
        }

        if (ag.hasContext) {
            char pb[8];
            snprintf(pb, sizeof(pb), "%d%%", ag.contextPct);
            g->setTextSize(1);
            g->setTextColor(MUTED);
            g->setCursor(pctX + pctW - (int)strlen(pb) * 6, ly + 5);
            g->print(pb);
        }
    }

    (void)opcaoArmada;
}

// ====================================================================
//  A TELA NOVA (pagina 0 em pe)
// ====================================================================
//
// A primeira tela do painel, escolhida em prancheta (ver o canvas "Tela 1 do
// Claudinho"): o nome DIGITANDO no lugar do bicho do cabecalho, a fileira com
// o bicho no CENTRO, os limites em ANEIS e a mesma lista de sessoes da
// principal. A principal continua inteira na pagina 1 — as duas convivem.
//
// A geometria REUSA as constantes da principal de proposito: topo em
// R_TOPO_FIM, aneis na faixa R_LIM_Y..R_LIM_Y+R_LIM_H e lista em R_SES_Y.
// E isso que faz os hit-tests (cartao de sessao, atalhos de percentual,
// turma) valerem nas duas paginas sem geometria dobrada.

// ---- O nome digitando ----
// Corpo 3 da grade (18 px por letra), o degrau proporcional abaixo da hora em
// corpo 4 — "CLAUDINHO" mede 162 px e a hora 120, cabendo nos 292 uteis.
const char NOME_PAINEL[]   = "CLAUDINHO";
const int  NOME_SZ         = 3;
const int  NOME_LEN        = 9;
// Uma letra a cada 320 ms; nome completo, o cursor pisca por ~2,5 s e o ciclo
// recomeca. Todos os quadros saem pelo quadro barato (ui::redrawAnimacao): em
// pe ~11 ms, junto com a turma; deitado, onde o nome e o cabecalho de toda
// tela, ~19 ms quando so ele anda.
const uint32_t NOME_LETRA_MS  = 320;
const uint32_t NOME_CURSOR_MS = 400;
const int      NOME_PISCADAS  = 6;      // 6 meias-fases = ~2,4 s de pausa

int      g_nomeLetras  = 0;     // quantas letras ja estao na tela
int      g_nomeFase    = 0;     // piscadas do cursor na pausa
bool     g_nomeCursor  = true;
uint32_t g_nomeMs      = 0;

// `xLimite` e onde comeca o que vier a direita (a hora). O CURSOR RESPEITA ESSE
// limite e o nome nao precisa: "CLAUDINHO" em corpo 3 mede 162 px e cabe nos
// 164 que sobram, mas o cursor da celula seguinte pediria mais 12 e escrevia
// por cima do primeiro digito do relogio.
//
// Isto so apareceu na FOTO da placa. A conta dizia que cabia porque media o
// nome, e o cursor e um decimo elemento que nenhuma das duas larguras previa —
// e a colisao de 4 px nao aparece em nenhum teste, porque o painel nao recorta:
// ele simplesmente desenha um por cima do outro.
//
// Cortar o cursor em vez de encolher o nome e a escolha certa: o corpo do nome
// e proporcional ao da hora de proposito, e o cursor e enfeite da digitacao. Na
// pratica, em pe, ele pisca ate a oitava letra e some na nona, o que le como
// "terminou de escrever". Deitado sobra largura, e ele pisca no fim do nome.
//
// Onde o cabecalho deixa de ser do nome: o inicio da hora em pe, o da folhinha
// deitado (ver ui::limiteDoNomeDeitado). Uma funcao so para as duas, e e ela
// que o nome consulta — com o desenho completo e o redesenho parcial medindo
// cada um o seu, o cursor deitado sumia no parcial e o piscar so aparecia no
// redesenho inteiro, a cada ~2 s.
int limiteDoNome(const Status &s) {
    if (!display::retrato()) return ui::limiteDoNomeDeitado(s);
    if (!s.clock.known) return PANEL_W - R_MARG;
    return PANEL_W - R_MARG - larguraHora(s.clock) - 6;
}

// O nome, na faixa dele LIMPA antes: o quadro novo pode ter menos letras que o
// anterior, e o blit nao apaga nada sozinho. A faixa e o que o nome PODE
// ocupar — as nove letras e o cursor depois delas, ate o limite, porque passar
// dele apagaria o primeiro digito da hora. O cabecalho completo e o quadro de
// animacao (ui::redrawAnimacao) passam os dois por aqui; o fim da faixa volta
// para o quadro saber ate onde enviar.
int drawNomeCabecalho(Arduino_Canvas *g, const Status &s) {
    const int xLimite = limiteDoNome(s);
    const int maximo  = R_MARG + NOME_LEN * 6 * NOME_SZ + 2 + 4 * NOME_SZ;
    const int fim     = maximo < xLimite ? maximo : xLimite;
    // Centrado na faixa do cabecalho como a hora (ver drawHeaderRetrato).
    const int y = (R_HDR_LINHA - 8 * NOME_SZ) / 2;
    if (fim > R_MARG) g->fillRect(R_MARG, y, fim - R_MARG, 8 * NOME_SZ, BG);
    g->setTextColor(LARANJA);
    g->setTextSize(NOME_SZ);
    g->setCursor(R_MARG, y);
    for (int i = 0; i < g_nomeLetras; i++) g->print(NOME_PAINEL[i]);

    // O cursor e um bloco cheio na celula seguinte, como o de terminal.
    if (g_nomeCursor) {
        const int cx = R_MARG + g_nomeLetras * 6 * NOME_SZ + 2;
        const int cw = 4 * NOME_SZ;
        if (cx + cw <= xLimite)
            g->fillRect(cx, y, cw, 8 * NOME_SZ, LARANJA);
    }
    return fim;
}

uint32_t sorteio(uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ h >> 13) * 1274126177u;
    return h ^ h >> 16;
}

// ---- Os temas da tela nova ----
// O Natal, o ano novo, o Olho de brasa e a Vila de papel vestem a mesma tela: o que e
// horizontal junta alguma coisa, algo cai pela tela e alguem cruza o rodape. Quem escolhe
// e o painel de ajustes, ou a data (ver ajustes::temaEmCena). O enfeite nunca cobre um
// dado: o que se mexe so pinta onde a tela esta vazia (ver `enfeitar`).
namespace aj = ::ajustes;
int g_escolha = aj::AUTO;        // o que o painel de ajustes diz
int g_doDia   = aj::NORMAL;      // o que AUTO daria hoje
int g_tema    = aj::NORMAL;      // o que veste a tela; nunca AUTO nem um de tela propria
int g_propria = 0;               // o tema de tela propria no ar; 0 = a tela de sempre

const uint16_t NEVE        = RGB565(238, 243, 255);
const uint16_t NEVE_SOMBRA = RGB565(180, 195, 232);
const uint16_t FOLHA       = RGB565(236, 226, 202);     // o papel, e a sombra dele
const uint16_t FOLHA_SOMBRA = RGB565(150, 144, 132);
const uint16_t FESTA[] = {RGB565(255, 206,  92), RGB565(255, 112, 168),
                          RGB565( 92, 214, 214), RGB565(250, 246, 232)};
const uint16_t RETALHO[] = {RGB565( 86, 150, 164), RGB565(214, 164,  66),
                            RGB565(146,  92, 150)};

// O indice de um ponto da tela no framebuffer, que esta sempre em pe.
uint32_t posNoQuadro(int x, int y) {
    return display::retrato() ? y * PANEL_W + x : x * PANEL_W + PANEL_W - 1 - y;
}

// O que assentou numa borda, com a base em `y` e subindo ate `alto`: neve, papel rasgado,
// confete ou brasa.
void drawMonte(Arduino_Canvas *g, int x, int y, int w, int alto, bool noEscuro = false) {
    if (g_tema == aj::NORMAL) return;
    const auto cor = [&](uint16_t c) {
        return noEscuro ? misturar(c, RGB565(27, 33, 62), 60, 100) : c;
    };
    if (g_tema == aj::NATAL || g_tema == aj::PAPEL) {
        const bool papel = g_tema == aj::PAPEL;
        for (int i = 0; i < w; i++) {
            const int h = i < 2 || i >= w - 2
                              ? 1 : 1 + sorteio((x + i) / (papel ? 3 : 4), y) % alto;
            g->drawFastVLine(x + i, y - h, h, cor(papel ? FOLHA : NEVE));
        }
        g->drawFastHLine(x, y - 1, w, cor(papel ? FOLHA_SOMBRA : NEVE_SOMBRA));
        return;
    }
    for (int i = 0; i < w; i++) {
        const uint32_t s = sorteio(x + i, y * 3);
        const bool em2 = alto > 1 && s % 11 == 0;
        if (g_tema == aj::ANO_NOVO) {
            if (s % 5 < 3) g->drawPixel(x + i, y - 1, cor(FESTA[(s >> 4) % 4]));
            if (em2)       g->drawPixel(x + i, y - 2, cor(FESTA[(s >> 6) % 4]));
        } else {
            g->drawPixel(x + i, y - 1,
                         cor(s % 5 ? misturar(RGB565(104, 24, 34), RGB565(196, 60, 40),
                                              (s >> 8) % 100, 100)
                                   : RGB565(255, 170, 84)));
            if (em2) g->drawPixel(x + i, y - 2, cor(RGB565(176, 66, 36)));
        }
    }
}

// No alto de um anel: a neve ou o confete, mais grosso no meio e escorrendo um pouco para
// dentro. Na Vila de papel, o anel e um recorte preso com duas fitas.
void drawCapaDoAnel(Arduino_Canvas *g, int cx, int cy, int r1, int r2) {
    const auto ponto = [&](float a, float q, uint16_t c) {
        g->drawPixel(lroundf(cx + q * cosf(a)), lroundf(cy + q * sinf(a)), c);
    };
    const float GRAU = (float)M_PI / 180;
    if (g_tema == aj::NATAL || g_tema == aj::ANO_NOVO)
        for (float a = -150; a < -32; a += 0.4f) {
            const float k = sinf((a + 150) / 118 * (float)M_PI);
            const float c = cosf(a * GRAU), s = sinf(a * GRAU);
            const float fora = r1 + 0.5f + k * (2 + r1 / 34);
            for (float q = r1 - k * (1.5f + (int)(a + 150) / 4 % 3); q <= fora; q += 0.5f) {
                const int x = lroundf(cx + q * c), y = lroundf(cy + q * s);
                const uint32_t h = sorteio(x / 2, y);
                g->drawPixel(x, y, g_tema == aj::NATAL ? NEVE
                                   : h % 3 == 0 ? RGB565(206, 148, 52)
                                                : FESTA[h % 7 < 4 ? 0 : (h >> 5) % 4]);
            }
        }
    if (g_tema != aj::PAPEL) return;
    for (int k = 0; k < 720; k++) {
        const float a = k * GRAU / 2;
        ponto(a, r1 + 1 + (sorteio(k / 10, cx) % 3 == 0), FOLHA);
        ponto(a, r2 - 1, FOLHA_SOMBRA);
    }
    uint16_t *fb = g->getFramebuffer();
    for (int grau : {-128, -48}) {
        const float c = cosf(grau * GRAU), s = sinf(grau * GRAU);
        const float meio = (r1 + r2) / 2 + 3, comp = r1 / 4.6f, larg = r1 / 13.0f;
        const int fx = lroundf(cx + meio * c), fy = lroundf(cy + meio * s), d = comp + larg + 1;
        for (int j = -d; j <= d; j++)
            for (int i = -d; i <= d; i++) {
                if (fabsf(i * c + j * s) > comp || fabsf(j * c - i * s) > larg) continue;
                uint16_t &p = fb[posNoQuadro(fx + i, fy + j)];
                p = misturar(p, RGB565(232, 214, 160), 62, 100);
            }
    }
}

// O Olho de brasa: um aro em degrade por dentro do anel, com seis losangos dando a volta
// (ver girarIris). A cor e conta do ponto, para o losango saber o que havia atras dele.
struct Iris { int cx, cy, r2; };
std::vector<Iris> g_iris;

uint16_t corDaIris(int i, int j, int r2) {
    const float larg = r2 > 40 ? 9 : 5, d = hypotf(i, j), k = (d - (r2 - larg - 1)) / larg;
    if (k < 0 || d > r2 - 1) return BG;
    if (k < 0.14f) return RGB565(255, 150, 70);
    const uint16_t c = misturar(RGB565(214, 62, 36), RGB565(78, 14, 30), k * 100, 100);
    const float raio = fmodf(atan2f(j, i) * 36 / (float)M_PI + 99, 2);
    return fabsf(raio - 1) < 0.3f ? misturar(c, RGB565(255, 140, 60), 26, 100) : c;
}

// Antes do percentual, que fica por cima dela.
void drawIris(Arduino_Canvas *g, int cx, int cy, int r2) {
    if (g_tema != aj::BRASA) return;
    g_iris.push_back({cx, cy, r2});
    for (int j = -r2; j <= r2; j++)
        for (int i = -r2; i <= r2; i++) {
            const uint16_t c = corDaIris(i, j, r2);
            if (c != BG) g->drawPixel(cx + i, cy + j, c);
        }
}

// O cenario parado atras dos aneis: a lua em brasa e os bambus, ou a serra de papel.
void drawCena(Arduino_Canvas *g) {
    const bool emPe = display::retrato();
    const int  chao = emPe ? 206 : 191, teto = emPe ? 108 : 50, W = display::telaW();
    if (g_tema == aj::BRASA) {
        const int cx = emPe ? 132 : 198, cy = emPe ? 125 : 76, r = emPe ? 12 : 18;
        for (int j = -r; j <= r; j++)
            for (int i = -r; i <= r; i++)
                if (i * i + j * j <= r * (r + 0.6f))
                    g->drawPixel(cx + i, cy + j,
                                 misturar(RGB565(255, 176, 92), RGB565(186, 56, 38),
                                          (j + r) * 50 / r, 100));
        g->fillRect(cx - r - 9, cy + r / 3, r + 10, 2, BG);
        g->fillRect(cx - 4, cy + r / 3 + 4, r + 14, 2, BG);
        for (int k = 0; !emPe && k < 4; k++) {
            const int x = (k < 2 ? 3 : 470) + k % 2 * 5, lado = k < 2 ? 1 : -1;
            const uint16_t c = k % 2 ? RGB565(46, 18, 26) : RGB565(84, 34, 38);
            g->fillRect(x, teto + k % 2 * 16, 2, chao - teto - k % 2 * 16, c);
            for (int y = 60 + k % 2 * 9; y < chao; y += 17) {
                g->drawFastHLine(x - 1, y, 4, RGB565(96, 38, 40));
                for (int n = 0; n < 7; n++) g->drawPixel(x + lado * (2 + n), y - 2 + n / 2, c);
            }
        }
    }
    if (g_tema != aj::PAPEL) return;
    const struct { int alto, passo, desvio; uint16_t cor, fio, gelo; } SERRAS[] = {
        {emPe ? 34 : 52, emPe ? 61 : 83, 31,
         RGB565(18, 24, 36), RGB565(34, 42, 58), RGB565(62, 70, 88)},
        {emPe ? 22 : 34, emPe ? 43 : 57, 62,
         RGB565(24, 32, 46), RGB565(44, 54, 72), RGB565(84, 92, 108)}};
    for (const auto &m : SERRAS)
        for (int x = 0; x < W; x++) {
            const int u = (x + m.desvio) % m.passo;
            const int pico = m.alto - sorteio((x + m.desvio) / m.passo, m.desvio) % (m.alto / 2);
            const int h = pico - abs(u - m.passo / 2) * 5 / 4;
            if (h <= 0) continue;
            g->drawFastVLine(x, chao - h, h, m.cor);
            if (h > 6 && h > pico - 9) g->drawFastVLine(x, chao - h, 4 - (x % 5 > 2), m.gelo);
            g->drawPixel(x, chao - h, m.fio);
        }
    for (int n = 0; n < W / 32; n++) {
        const int x = (n * 37 + sorteio(n, 9) % 19) % W, h = 10 + sorteio(n, 4) % 7;
        for (int j = 0; j < h; j++) {
            const int w = 1 + j % 5 + j / 5;
            g->drawFastHLine(x - w, chao - h + j, 2 * w + 1,
                             j % 5 == 4 ? RGB565(40, 62, 62) : RGB565(24, 46, 48));
        }
    }
    g->drawFastHLine(0, chao, W, RGB565(50, 58, 74));
    if (emPe) return;
    // A lua e tres estrelas, penduradas na linha do cabecalho.
    const uint16_t fio = RGB565(96, 92, 88);
    g->drawFastVLine(198, teto, 14, fio);
    for (int j = -12; j <= 12; j++)
        for (int i = -12; i <= 12; i++)
            if (i * i + j * j <= 151 && (i - 7) * (i - 7) + (j + 4) * (j + 4) > 115)
                g->drawPixel(198 + i, 76 + j, RGB565(238, 222, 160));
    const int ESTRELAS[][2] = {{398, 70}, {424, 82}, {450, 66}};
    for (const auto &e : ESTRELAS) {
        const uint16_t c = RGB565(226, 196, 108);
        g->drawFastVLine(e[0], teto, e[1] - teto, fio);
        g->fillRect(e[0] - 1, e[1] - 4, 3, 9, c);
        g->fillRect(e[0] - 4, e[1] - 1, 9, 3, c);
        g->fillRect(e[0] - 2, e[1] - 2, 5, 5, c);
    }
}

// ---- Os aneis de limite ----
// A mesma faixa das colunas da principal (R_LIM_Y, altura R_LIM_H): e isso que
// mantem os atalhos de toque (alvoPctSessao/alvoPctSemana) valendo aqui.
// 38 e nao 40, e o preco veio de MEDIDA e nao de gosto: a coluna tem 143 px e o
// texto ao lado precisa de 61 para o pior prazo real ("12h05m", 59 px somando o
// xAdvance da DejaVu). Com o anel em 80 sobravam 55, e o instante saia cortado
// no meio — "12:09a" apareceu na foto da placa. Quatro pixels de anel compram a
// linha inteira de volta.
const int ANEL_R1 = 38;                 // raio externo: diametro 76
const int ANEL_R2 = 29;                 // 9 px de espessura

// O centro dos aneis sai do VAO REAL — da divisoria do topo (R_TOPO_FIM) ao
// PRIMEIRO CARTAO da lista, e o cartao e nao o `R_SES_Y`, porque o que o olho
// mede e a borda que ele ve. NAO se herda o meio da faixa de limites da tela
// principal (`R_LIM_Y + R_LIM_H / 2`): aquela faixa foi dimensionada para
// colunas de card, mais altas do que um anel.
//
// E A BARRA DO FABLE ENTRA NA CONTA. Ela e fina e apagada, e a primeira versao
// a tratou como enfeite que nao pesa — com a barra ainda invisivel (a API viva
// nao publicava o campo), centrar so o anel era de fato o certo. Assim que ela
// acendeu, virou conteudo embaixo dos aneis, e o centro sem ela empurrava o par
// contra a lista. O bloco que se centra e anel MAIS barra.
const int ANEL_TETO  = R_TOPO_FIM;                  // 106
const int ANEL_CHAO  = R_SES_Y + 8;                 // 228, o topo do 1o cartao
const int FABLE_ALT  = 24;                          // a linha do Fable, com o vao
const int ANEL_CY    = (ANEL_TETO + ANEL_CHAO - FABLE_ALT) / 2;   // 155

// Um trecho do anel em "graus de percentual": 0..100 vira 0..360 a partir do
// topo, em sentido horario. O fillArc do Arduino_GFX conta graus do leste,
// entao o topo e 270.
void arcoPct(Arduino_Canvas *g, int cx, float dePct, float atePct,
             uint16_t cor) {
    if (atePct <= dePct) return;
    g->fillArc(cx, ANEL_CY, ANEL_R1, ANEL_R2,
               270.0f + dePct * 3.6f, 270.0f + atePct * 3.6f, cor);
}

// A largura real de um texto na DejaVu. Proporcional: contar caractere aqui
// mentiria, e foi contando que a coluna estourou.
// CUIDADO, ELA MEXE NA FONTE DO CANVAS: mede na DejaVu e devolve a EMBUTIDA,
// que e o estado padrao — nao o que estava antes, porque `gfxFont` e protegido
// e nao ha como ler a fonte corrente para restaura-la. Chamar isto no meio de
// um bloco que ja esta na DejaVu derruba o texto seguinte para a grade (ver
// drawAnelDeitado, onde isso custou o alinhamento de uma linha inteira).
int larguraDejaVu(Arduino_Canvas *g, const std::string &t) {
    if (t.empty()) return 0;
    int16_t x1, y1; uint16_t w, h;
    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->getTextBounds(t.c_str(), 0, 0, &x1, &y1, &w, &h);
    g->setFont();
    return (int)w;
}

// O instante do reset, no formato que cabe em `maxW`. Vazio quando nao ha o que
// dizer.
//
// SEMPRE EM 24H, inclusive na sessao, e isso e conserto e nao gosto: a API
// manda "12:09am" e o relogio do cabecalho, dois centimetros acima, diz "21:47".
// Duas convencoes de hora na mesma tela e uma conta que quem olha tem que fazer
// de cabeca. Em 24h a mesma informacao cai de 64 para 50 px, que e o que faz ela
// caber ao lado do anel.
//
// A cascata e a mesma do rodape da tela principal, e sacrifica na mesma ordem:
// primeiro o dia por extenso vira as tres letras de sempre, depois cai a HORA,
// que e informacao de verdade mas e a segunda pergunta — "cai no sabado" decide
// mais do que "as 23h".
std::string instanteCurto(Arduino_Canvas *g, const Metric &m, const Clock *rel,
                          int maxW) {
    if (!m.known || m.at.empty() || m.at == "-") return "";

    const std::string hora = horaDoReset(m, rel);
    const size_t abre = m.at.find('(');
    if (abre == std::string::npos) {
        // Janela de HORAS: a API manda relogio ("12:09am"). A conta da placa
        // devolve o mesmo instante em 24h; sem relogio na placa, o texto da API
        // e melhor do que nada.
        return hora.empty() ? m.at : hora;
    }

    // Janela de DIAS: a API manda data com o dia por extenso.
    std::string dia = m.at;
    const size_t fecha = dia.find(')', abre);
    if (fecha != std::string::npos && fecha > abre + 1)
        dia = dia.substr(abre + 1, fecha - abre - 1);
    if (dia.size() > 3) dia = dia.substr(0, 3);

    if (!hora.empty()) {
        const std::string completo = dia + " " + hora;
        if (larguraDejaVu(g, completo) <= maxW) return completo;
    }
    return dia;
}

// UM limite, dentro da coluna `colX`..`colX+colW`: o anel a esquerda e os dois
// numeros a direita, o CONJUNTO centrado na coluna.
//
// SEM ROTULO. "SESSAO" e "SEMANA" sairam a pedido, e a coluna precisava dos
// dois: o percentual mora no miolo do anel e o rotulo repetia, em corpo 1, o
// que a posicao ja dizia — a esquerda e a janela curta, a direita e a semana.
// O que ele custava era largura, e largura era exatamente o que faltava.
//
// O conjunto e CENTRADO e nao encostado na margem: com o anel colado na
// esquerda, o texto sobrava para dentro da coluna vizinha e o instante da
// sessao encostava no anel da semana (visto na foto da placa, nao na conta).
void drawAnelLimite(Arduino_Canvas *g, int colX, int colW, const Metric &m,
                    int janelaSeg = 0, const Clock *rel = nullptr) {
    const int GAP    = 6;
    const int maxTxt = colW - ANEL_R1 * 2 - GAP;      // 61 px

    // Os dois textos primeiro: e a largura deles que decide onde o anel comeca.
    // O instante ja nasce cortado na medida — a cascata dele escolhe QUE parte
    // sai, o que e sempre melhor do que perder a ultima letra.
    const std::string prazo = m.known && !m.resets.empty() ? m.resets : "-";
    const std::string inst  = instanteCurto(g, m, rel, maxTxt);

    const int pw = larguraDejaVu(g, prazo);
    const int iw = larguraDejaVu(g, inst);
    int txtW = pw > iw ? pw : iw;
    if (txtW > maxTxt) txtW = maxTxt;

    const int total = ANEL_R1 * 2 + GAP + txtW;
    const int x0    = colX + (colW - total) / 2;
    const int cx    = x0 + ANEL_R1;
    const int txtX  = x0 + ANEL_R1 * 2 + GAP;
    // O trilho inteiro primeiro; os trechos coloridos por cima. E o mesmo
    // desenho da barra reta (ver drawBar), dobrado em circulo: gasto na cor do
    // nivel, folga ate o ritmo na cor apagada, fresta de trilho quando o gasto
    // passou do ritmo.
    g->fillArc(cx, ANEL_CY, ANEL_R1, ANEL_R2, 0, 360, TRACK);

    if (m.known) {
        const uint16_t cor = colorOf(m.level);
        const int rp = ritmoPct(m, janelaSeg);
        const float pct = (float)(m.pct < 0 ? 0 : (m.pct > 100 ? 100 : m.pct));
        if (rp < 0) {
            arcoPct(g, cx, 0, pct, cor);
        } else if (pct > (float)rp) {
            // PASSOU DO RITMO: a fresta de ~2 graus de trilho cravada na
            // posicao do ritmo, como a da barra reta — quem diz "passou" e so
            // ela, sem cor nova.
            arcoPct(g, cx, 0, pct, cor);
            const float fr = (float)rp;
            g->fillArc(cx, ANEL_CY, ANEL_R1, ANEL_R2,
                       270.0f + fr * 3.6f - 2.0f, 270.0f + fr * 3.6f, TRACK);
        } else {
            arcoPct(g, cx, 0, (float)rp, misturar(TRACK, cor, RITMO_FOLGA, 100));
            arcoPct(g, cx, 0, pct, cor);
        }
    }

    drawIris(g, cx, ANEL_CY, ANEL_R2);

    // O percentual no MIOLO, corpo 2 da grade na cor do nivel — e o numero que
    // esta tela inteira existe para dizer de longe.
    const std::string pct = pctText(m);
    g->setTextColor(!m.known || m.memoria
                        ? MUTED : (g_stale ? MUTED : colorOf(m.level)));
    g->setTextSize(2);
    g->setCursor(cx - (int)pct.size() * 6, ANEL_CY - 8);
    g->print(pct.c_str());

    // Os dois numeros ao LADO do anel, centrados na altura dele: o prazo em
    // cima, na cor do texto, e o instante embaixo, apagado. Sem rotulo — a
    // posicao ja diz qual janela e, e o percentual mora no miolo do anel.
    //
    // O corte e por MEDIDA contra `txtW`, e nao por contagem: a DejaVu e
    // proporcional, entao contar caractere deixaria uns curtos e outros
    // invadindo o anel vizinho — que foi exatamente o defeito da foto.
    auto cortar = [&](std::string t) {
        int16_t x1, y1; uint16_t tw, th;
        while (!t.empty()) {
            g->getTextBounds(t.c_str(), 0, 0, &x1, &y1, &tw, &th);
            if ((int)tw <= txtW) break;
            t.pop_back();
        }
        return t;
    };

    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(m.known && !m.memoria ? fgColor() : MUTED);
    g->setCursor(txtX, ANEL_CY - 2);
    g->print(cortar(prazo).c_str());

    if (!inst.empty()) {
        g->setTextColor(MUTED);
        g->setCursor(txtX, ANEL_CY + 16);
        g->print(cortar(inst).c_str());
    }
    g->setFont();
    drawCapaDoAnel(g, cx, ANEL_CY, ANEL_R1, ANEL_R2);
}

// ---- A barra do FABLE ----
// Discreta DE PROPOSITO: cinza, sem cor de nivel, na fresta entre os aneis e a
// lista. E consumo informativo, nao limite que pede acao — foi o pedido.
// So aparece quando a API publica o campo; contra uma API antiga a fresta fica
// vazia e nada na tela denuncia que falta algo.
// Abaixo do anel, e e ela que fecha o bloco centrado (ver ANEL_CY). O rotulo
// tem 8 px de altura e a barra de 3 fica centrada nessa mesma linha, entao o
// bloco vai de FABLE_Y-1 a FABLE_Y+7.
//
// 16 px de vao e nao 8: colada no anel ela lia como legenda dele, e nao como
// uma terceira medida. O respiro sai do proprio bloco (FABLE_ALT sobe junto),
// entao o conjunto continua centrado e o anel apenas sobe os mesmos 4 px.
const int FABLE_Y = ANEL_CY + ANEL_R1 + 16;     // 209

// A linha inteira mede 204 px e fica CENTRADA, em vez de ir de margem a margem
// como as barras dos limites. Sao 30% a menos de largura, 15% recolhidos de
// cada lado: de margem a margem ela tinha o mesmo peso horizontal dos aneis
// logo acima, e competia com eles — o Fable e informacao de canto de olho, e o
// tamanho tem que dizer isso antes de o texto dizer.
const int FABLE_W    = 204;
const int FABLE_ROT  = 5 * 6;      // "FABLE" na grade de 6 px
const int FABLE_NUM  = 4 * 6;      // reservado para "100%", o pior caso
const int FABLE_GAP  = 8;

void drawFableRetrato(Arduino_Canvas *g, const Status &s) {
    if (!s.fableKnown) return;

    // A COR e a do nivel, como nos aneis e nas barras dos limites: verde ate
    // 50%, amarela ate 80, vermelha acima. Ela vem resolvida do servidor (ver
    // `colors.fable`), entao a placa nao tem limiar proprio para discordar.
    //
    // O ROTULO fica apagado de proposito, e so a barra e o numero pegam cor: o
    // que muda aqui e a medida, nao o nome dela — e a mesma divisao de papeis
    // dos cartoes de limite.
    const uint16_t cor = s.fableMemoria ? MUTED : colorOf(s.fableLevel);

    const int x0 = (PANEL_W - FABLE_W) / 2;
    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(x0, FABLE_Y - 1);
    g->print("FABLE");

    // O numero e alinhado a DIREITA dentro de uma coluna de largura fixa: assim
    // a barra nao muda de tamanho quando o percentual passa de uma casa para
    // duas, e as duas leituras seguidas ficam comparaveis.
    char pb[8];
    snprintf(pb, sizeof(pb), "%d%%", s.fablePct);
    const int numX = x0 + FABLE_W - FABLE_NUM;
    g->setTextColor(cor);
    g->setCursor(numX + FABLE_NUM - (int)strlen(pb) * 6, FABLE_Y - 1);
    g->print(pb);

    const int bx = x0 + FABLE_ROT + FABLE_GAP;
    const int bw = numX - FABLE_GAP - bx;
    g->fillRoundRect(bx, FABLE_Y + 1, bw, 3, 1, CARD);
    int fill = bw * (s.fablePct < 0 ? 0 : (s.fablePct > 100 ? 100 : s.fablePct)) / 100;
    if (fill > 0 && fill < 3) fill = 3;
    if (fill > 0) g->fillRoundRect(bx, FABLE_Y + 1, fill, 3, 1, cor);
}

// ====================================================================
//  OS AGENTES (as sessoes, nas duas orientacoes)
// ====================================================================
//
// O BICHO DIZ O ESTADO. Cada agente mora num lote da mesma rua, todos do mesmo tamanho e
// quem roda primeiro: o bicho embaixo do poste, o meio-fio que e o contexto, e a
// placa com o nome. So quem trabalha ou espera voce tem LUZ, e ela enche o lote e acende
// a placa por dentro: de longe, aceso e quem anda e apagado e quem parou. Rodando, a luz
// e laranja e o bicho anda. Esperando voce, e vermelha e ele acena. Quem acabou agora
// sorri no escuro, com a placa verde e o sinal de concluido. Quem parou dorme.
//
// A geometria, e quem entra, moram em lib/layout e lib/grupos.
const uint16_t CLARO    = RGB565(163, 172, 185);   // se le, sem disputar
const uint16_t F_PARADO = RGB565( 18,  22,  30);   // atras da estrela do app
const int      APP_L    = 12;       // o lado do icone do app do Claude

// Com o dado velho tudo perde a cor.
uint16_t viva(uint16_t cor) { return g_stale ? MUTED : cor; }

// So o forasteiro se anuncia: agente local nao ganha marca (ver ROXO_PC2).
bool deFora(const Agent &a) { return a.origem && !tagDe(a.tag).empty(); }

bool ehClaude(const Agent &a) { return a.agent.empty() || a.agent == "claude"; }

// Sem modelo ainda (a sessao acabou de abrir), o nome da CLI.
std::string modeloDe(const Agent &a) {
    return a.model.empty() ? provedores::nomeDe(a.agent) : a.model;
}

// O esforco por extenso, abreviado ou nada: o que couber em `larg` pixels.
std::string esforcoEm(const Agent &a, int larg) {
    for (const std::string &e : {a.effort, effortCurto(a.effort)})
        if ((int)e.size() * 6 <= larg) return e;
    return "";
}

// O icone do app do Claude: diz que a sessao e de la, e nao do terminal.
void drawIconeApp(Arduino_Canvas *g, int x, int y, uint16_t quadro,
                  uint16_t estrela) {
    g->fillRoundRect(x, y, APP_L, APP_L, 3, quadro);
    drawIconeProvedor(g, x + 1, y + 1, provedores::estrelaDoApp(), estrela, quadro);
}

// Na sessao viva: na cor da marca, ou cinza com o dado velho.
void drawIconeApp(Arduino_Canvas *g, int x, int y) {
    drawIconeApp(g, x, y, viva(LARANJA), g_stale ? F_PARADO : FG);
}

// O que a sessao e, depois do Claude dela: o icone do app, o modelo e o esforco.
void drawChipsSessao(Arduino_Canvas *g, int x, int y, const Agent &a, int lim) {
    if (a.app) {
        drawIconeApp(g, x, y + 1);
        x += APP_L + 4;
    }
    const int w = drawChip(g, x, y, modeloNoChip(modeloDe(a), (lim - x - 8) / 6),
                           fgColor(), lim);
    if (w) x += w + 4;
    drawChip(g, x, y, esforcoEm(a, lim - x - 8), viva(C_YELL), lim);
}

// Texto na fonte corrente.
void escrever(Arduino_Canvas *g, int x, int y, const std::string &t, uint16_t cor) {
    g->setTextColor(cor);
    g->setCursor(x, y);
    g->print(t.c_str());
}

// Em negrito: cada letra duas vezes, e 7 px de passo para elas nao se tocarem.
void escreverNegrito(Arduino_Canvas *g, int x, int y, const std::string &t, uint16_t cor) {
    for (size_t i = 0; i < t.size() * 2; i++)
        escrever(g, x + 7 * (i / 2) + i % 2, y, t.substr(i / 2, 1), cor);
}

// ---- A rua ----
enum Estado { RODA, ESPERA, PRONTO, PARADO };

Estado estadoDe(const Agent &a) {
    return a.state == AgentState::Blocked ? ESPERA
           : a.state == AgentState::Working ? RODA
           : grupos::acabouAgora(a) ? PRONTO : PARADO;
}

// As cores de cada estado: a palavra, a lampada, a borda da placa e a luz em 8 bits por
// canal, que em 565 a mistura vira degrau. PRONTO e PARADO nao tem luz.
struct Tema {
    const char *nome;
    uint16_t    palavra, lampada, borda;
    int         r, g, b;
};
const Tema TEMAS[] = {
    {"rodando", RGB565(255, 190, 140), RGB565(245, 154,  91), RGB565(255, 224, 176), 255, 188,  92},
    {"espera",  RGB565(255, 160, 152), RGB565(240,  96,  92), RGB565(255, 176, 168), 255,  92,  86},
    {"pronto",  RGB565(132, 226, 164), RGB565( 72, 196, 124), RGB565(104, 214, 148),   0,   0,   0},
    {"parado",  RGB565(154, 164, 196), RGB565( 44,  49,  80), RGB565( 74,  84, 118),   0,   0,   0},
};
const uint16_t CALCADA = RGB565(18, 20, 31);

// Um lote, e as medidas que o desenho completo e o quadro de animacao dividem. `x` e
// `y` sao da tela; o resto conta a partir deles.
struct Lote {
    int  x, y, w, h;
    int  xRua;            // os predios continuam de um lote para o outro
    int  wRua = display::telaW() - 2 * R_MARG;
    int  chao, esc;
    bool larga;           // cabem o estado e o tempo ao lado do poste
    int  poste, topo;     // a coluna e o alto do poste
    int  bicho;           // a coluna do bicho
    int  margem;          // dos dois lados da placa
    int  texto, passo;    // as linhas ao lado do poste

    Lote(const Alvo &c, int rua, int escala)
        : x(c.x), y(c.y), w(c.w), h(c.h), xRua(rua), chao(c.h - peDoLote(c.w)),
          esc(escala), larga(loteLargo(c.w)),
          // O tempo grande pede 47 px depois do poste; sem texto ali, ele vai ate a borda.
          poste(std::min(13 + 32 * escala, c.w - (larga ? 54 : 4))),
          topo(escala == 2 ? 14 : 5), bicho(std::max(1, poste - 6 - 32 * escala)),
          margem(c.w < 56 ? 1 : 4),
          texto(chao - (escala == 2 ? 38 : 29)), passo(escala == 2 ? 13 : 11) {}
};

// O que cada tema muda no fundo: o ceu (a cor no alto e quanto ela soma ate o chao), os
// predios, as janelas (uma acesa em cada `raras`) e o fio do telhado, preto quando nao ha.
enum Forma : uint8_t { PREDIO, PAGODE, SERRA };
struct Cenario {
    uint8_t ceu[6], predio[3], janela[3], telha[3], raras;
    Forma   forma;
};
const Cenario CENARIOS[aj::TEMAS_TELA] = {
    {},
    {{13, 18, 40, 29, 29, 48}, {23, 27, 56}, { 77,  70, 80}, {  0,   0,   0}, 5, PREDIO},
    {{13, 18, 40, 29, 29, 48}, {23, 27, 56}, { 77,  70, 80}, {118, 130, 172}, 5, PREDIO},
    {{12, 10, 38, 42, 18, 58}, {22, 18, 50}, {196, 150, 72}, { 96,  76, 112}, 3, PREDIO},
    {{24, 10, 22, 76, 22, 18}, {26, 10, 18}, {226, 104, 44}, {104,  34,  36}, 4, PAGODE},
    {{24, 32, 58, 20, 24, 34}, {40, 54, 76}, { 40,  54, 76}, {196, 196, 190}, 1, SERRA}};

// O fundo de um lote: o ceu, com os predios, as estrelas e o poste aceso em `forca` %, e
// a calcada. A cor e conta pura do ponto: o quadro de animacao repinta so o que esta atras
// do bicho e acha o mesmo ceu, e a neve sabe o que havia atras dela.
struct Fundo {
    Lote           l;
    const Tema    *t;
    const Cenario *c = &CENARIOS[g_tema];
    int            forca;              // 0 = apagado
    int            i, col, u, telhado, beira, canto, fio;      // da coluna escolhida
    bool           predio;

    Fundo(const Lote &lote, const Tema &tema, int f) : l(lote), t(&tema), forca(f) {}

    void coluna(int x) {
        i   = x;
        col = l.x - l.xRua + i;
        const uint32_t quadra = sorteio(col / 22, l.y);
        u       = col % 22;
        predio  = c->forma == SERRA || u >= (int)(quadra >> 8 & 3);
        telhado = l.chao - l.chao * (int)(20 + quadra % 30) / 100;
        if (c->forma == PAGODE) telhado += u < 2 || u > 19 ? -1 : u < 4 || u > 17;
        if (c->forma == SERRA)
            telhado = l.chao - std::max(2, l.chao * (int)(34 + quadra % 26) / 100 -
                                               abs(u - 11) * 13 / 10);
        // A luz morre antes do vizinho, senao o lote vira um cartao.
        beira   = std::min({i + 1, l.w - i, 12});
        // A rua tem os cantos redondos, e vai de margem a margem.
        canto = recuoDaBorda(col, l.wRua);
        fio   = recuoDaBorda(i, l.w);
    }

    // Aqui fica o texto ao lado do poste? Estrela ou floco atras de letra vira acento.
    bool atrasDoTexto(int j) const {
        return l.larga && i >= l.poste + 4 && j >= l.texto - 2 && j < l.chao;
    }

    // O fio que contorna o lote aceso.
    bool naBorda(int j) const {
        if (!forca) return false;
        if (j == fio || j == l.h - 1 - fio) return true;
        const int lado = std::min(i, l.w - 1 - i);
        return lado < 6 && lado == recuoDaBorda(j, l.h);
    }

    uint16_t cor(int j) const {
        // O ceu de papel e em cinco folhas, e nao em degrade.
        const int fundo = c->forma == SERRA ? j * 5 / l.chao * l.chao / 5 : j;
        int r = c->ceu[0] + c->ceu[3] * fundo / l.chao;
        int v = c->ceu[1] + c->ceu[4] * fundo / l.chao;
        int b = c->ceu[2] + c->ceu[5] * fundo / l.chao;
        const auto tinta = [&](const uint8_t *k) { r = k[0]; v = k[1]; b = k[2]; };
        const int  andar  = j - telhado;
        const bool beiral = c->forma == PAGODE && andar % 9 < 2;
        if (j >= l.chao) {
            r = 18; v = 20; b = 31;
        } else if (andar >= 0 && predio &&
                   (c->forma != PAGODE || beiral || (u > 3 && u < 19))) {
            const bool acesa = col % 6 == 3 && andar % 5 / 2 == 1 && !beiral &&
                               sorteio(col, l.y + andar / 5) % c->raras == 0;
            tinta(acesa ? c->janela : c->predio);
            if (!atrasDoTexto(j)) {
                if (c->telha[2] && (!andar || (beiral && andar % 9 == 0))) tinta(c->telha);
                if (c->forma == SERRA && andar > 0 && andar < 5 - (u % 4 > 1) && abs(u - 11) < 4) {
                    r = 150; v = 154; b = 164;
                }
            }
        } else if (j > 1 && j < l.chao * 6 / 10 && !atrasDoTexto(j)) {
            const uint32_t e = sorteio(col, l.y * 512 + j);
            if (e % 200 == 0) {
                const int k = 90 + (e >> 9) % 3 * 60;
                r = k; v = k + 8; b = std::min(255, k + 60);
            }
        }
        if (!forca) return RGB565(r, v, b);
        const auto clarear = [&](int k) {
            r += (t->r - r) * k / 100;
            v += (t->g - v) * k / 100;
            b += (t->b - b) * k / 100;
        };
        // A luz que enche o lote, mais forte perto do chao, e a do poste por cima.
        clarear((j < l.chao ? 24 + 32 * j / l.chao : 40) * beira / 12);
        const int luzY = l.topo + 4, luzH = l.chao - luzY, n = j - luzY;
        if (n >= 0 && n < luzH && i >= l.poste - 9 - (l.poste - 11) * n / luzH &&
            i < l.poste - 3 + 5 * n / luzH)
            clarear((75 - 51 * n / luzH) * forca / 100);
        if (naBorda(j)) clarear(t == &TEMAS[ESPERA] ? 90 : 70);
        return RGB565(r, v, b);
    }

    // Coluna por coluna, que e como o framebuffer esta deitado.
    void pintar(Arduino_Canvas *g, int x, int y, int w, int h) {
        for (int k = x; k < x + w; k++) {
            coluna(k);
            for (int j = y; j < y + h; j++)
                g->writePixelPreclipped(l.x + k, l.y + j,
                                        j < canto || j >= l.h - canto ? BG : cor(j));
        }
    }
};

// ---- O que se mexe por tras ----
// A luz da borda e o que cai: cada ponto guarda o que havia atras dele, e o quadro seguinte
// devolve.
struct Enfeite { uint32_t pos; uint16_t cor, fundo; };
std::vector<Enfeite> g_enfeites;

// So pinta se ali ainda estiver o `fundo`: o enfeite passa por tras de tudo.
void enfeitar(uint16_t *fb, int x, int y, uint16_t cor, uint16_t fundo) {
    const uint32_t pos = posNoQuadro(x, y);
    if (fb[pos] != fundo) return;
    g_enfeites.push_back({pos, cor, fundo});
    fb[pos] = cor;
}

void tirarEnfeites(Arduino_Canvas *g) {
    uint16_t *fb = g->getFramebuffer();
    for (const Enfeite &e : g_enfeites)
        if (fb[e.pos] == e.cor) fb[e.pos] = e.fundo;
    g_enfeites.clear();
}

// O ponto de luz que da a volta no lote de quem roda, com a cauda atras. `vez` defasa os
// lotes: em passo, eles piscariam juntos.
void darVolta(Arduino_Canvas *g, Fundo &f, int vez) {
    if (!f.forca || f.t != &TEMAS[RODA]) return;
    static const uint16_t LUZ = RGB565(255, 246, 228);
    const uint32_t VOLTA_MS = 3400;
    uint16_t *fb = g->getFramebuffer();
    const Lote &l = f.l;
    const int total = perimetro(l.w, l.h), cauda = total * 4 / 10;
    const int cabeca = (millis() + vez * VOLTA_MS * 3 / 8) % VOLTA_MS * total / VOLTA_MS;
    const auto ponto = [&](int i, int j, int forte) {
        f.coluna(i);
        const uint16_t atras = f.cor(j);
        enfeitar(fb, l.x + i, l.y + j, misturar(atras, LUZ, forte, 100), atras);
    };
    for (int atras = 0; atras < cauda; atras++) {
        int i, j;
        pontoDaBorda((cabeca - atras + total) % total, l.w, l.h, i, j);
        // Em %: cai mais depressa perto da cabeca. O segundo fio, por dentro, a engrossa.
        const int u = 100 - 100 * atras / cauda, q = u * (40 + u * 60 / 100) / 100;
        ponto(i, j, std::min(100, q * 13 / 10));
        ponto(i + (i < 5 ? 1 : i > l.w - 6 ? -1 : 0),
              j + (j < 5 ? 1 : j > l.h - 6 ? -1 : 0), q);
    }
}

// ---- Os bichos ----
// Numa caixa de 32x22 com o pe na ultima linha, em retangulos. `cor` e o indice em
// CORPO, REFLEXO, SOMBRA, OLHO e BRILHO.
struct Peca { int8_t x, y, w, h; uint8_t cor; };
enum { CORPO, REFLEXO, SOMBRA, OLHO, BRILHO };

const Peca CLAUDE[] = {
    {5, 1, 22, 15, CORPO}, {4, 2, 24, 13, CORPO}, {5, 1, 22, 2, REFLEXO},
    {4, 13, 24, 3, SOMBRA}, {0, 8, 4, 4, CORPO}, {0, 11, 4, 1, SOMBRA}};
const Peca CLAUDE_BRACO[] = {{28, 8, 4, 4, CORPO}, {28, 11, 4, 1, SOMBRA}};
const Peca CLAUDE_ACENO[] = {{28, 3, 3, 7, CORPO}, {28, 3, 3, 1, REFLEXO}};
const Peca CLAUDE_DORME[] = {
    {4, 7, 24, 15, CORPO}, {3, 9, 26, 12, CORPO}, {1, 16, 30, 5, CORPO},
    {5, 7, 22, 1, REFLEXO}, {3, 19, 26, 3, SOMBRA}, {1, 20, 30, 1, SOMBRA},
    {8, 14, 4, 1, OLHO}, {20, 14, 4, 1, OLHO}};
// O Pi e a letra: a barra com os olhos, e as duas pernas.
const Peca PI_[] = {
    {3, 1, 26, 9, CORPO}, {2, 2, 28, 7, CORPO}, {3, 1, 26, 2, REFLEXO},
    {2, 8, 28, 2, SOMBRA}};
const Peca PI_ACENO[] = {{29, -2, 3, 5, CORPO}, {29, -2, 3, 1, REFLEXO}};
const Peca PI_DORME[] = {
    {3, 8, 26, 9, CORPO}, {2, 9, 28, 7, CORPO}, {7, 17, 6, 5, CORPO},
    {19, 17, 7, 5, CORPO}, {4, 8, 24, 1, REFLEXO}, {2, 15, 28, 2, SOMBRA},
    {7, 20, 6, 2, SOMBRA}, {19, 20, 7, 2, SOMBRA}, {8, 12, 4, 1, OLHO},
    {20, 12, 4, 1, OLHO}};
const Peca ZZZ[] = {
    {0, 0, 4, 1, CORPO}, {2, 1, 1, 1, CORPO}, {1, 2, 1, 1, CORPO}, {0, 3, 4, 1, CORPO},
    {6, -5, 3, 1, REFLEXO}, {7, -4, 1, 1, REFLEXO}, {6, -3, 3, 1, REFLEXO}};
const Peca BALAO[] = {
    {1, 0, 6, 10, CORPO}, {0, 1, 8, 8, CORPO}, {2, 10, 3, 1, CORPO},
    {3, 11, 1, 1, CORPO}, {3, 2, 2, 5, REFLEXO}, {3, 8, 2, 1, REFLEXO}};

// O gorro de Natal, com a aba na linha 0.
const Peca GORRO[] = {
    {8, -4, 12, 2, CORPO}, {9, -6, 10, 2, CORPO}, {11, -7, 9, 1, CORPO},
    {18, -6, 4, 2, CORPO}, {8, -3, 12, 1, SOMBRA}, {7, -2, 15, 3, REFLEXO},
    {7, 0, 15, 1, OLHO}, {21, -5, 3, 3, REFLEXO}, {21, -3, 3, 1, OLHO}};

// O chapeu de festa.
const Peca CHAPEU[] = {
    {9, 0, 13, 1, CORPO}, {10, -2, 11, 2, REFLEXO}, {12, -4, 7, 2, SOMBRA},
    {13, -5, 5, 1, REFLEXO}, {14, -6, 3, 1, REFLEXO}, {14, -8, 3, 2, CORPO},
    {13, -7, 1, 1, CORPO}, {17, -7, 1, 1, CORPO}};
// A faixa na testa, na largura de cada bicho, e as pontas dela ao vento.
const Peca FAIXA[][2]  = {{{4, 1, 24, 2, CORPO}, {4, 1, 24, 1, REFLEXO}},
                          {{2, 1, 28, 2, CORPO}, {2, 1, 28, 1, REFLEXO}}};
const Peca PONTAS[][4] = {
    {{0, 1, 2, 2, CORPO}, {1, 0, 3, 1, REFLEXO}, {2, 2, 4, 1, CORPO}, {4, 3, 2, 1, CORPO}},
    {{0, 1, 2, 2, CORPO}, {1, 1, 3, 1, REFLEXO}, {2, 1, 4, 1, CORPO}, {4, 1, 2, 1, CORPO}}};
// O abafador de orelha, e o cachecol do Claude, que e quem tem pescoco.
const Peca ABAFADOR[][7] = {
    {{7, -1, 18, 1, CORPO}, {5, 0, 3, 1, CORPO}, {24, 0, 3, 1, CORPO}, {2, 2, 4, 6, REFLEXO},
     {26, 2, 4, 6, REFLEXO}, {2, 2, 4, 1, SOMBRA}, {26, 2, 4, 1, SOMBRA}},
    {{7, -1, 18, 1, CORPO}, {3, 0, 5, 1, CORPO}, {24, 0, 5, 1, CORPO}, {0, 2, 4, 6, REFLEXO},
     {28, 2, 4, 6, REFLEXO}, {0, 2, 4, 1, SOMBRA}, {28, 2, 4, 1, SOMBRA}}};
const Peca CACHECOL[] = {
    {4, 12, 24, 2, CORPO}, {8, 12, 4, 2, REFLEXO}, {16, 12, 4, 2, REFLEXO},
    {24, 12, 4, 2, REFLEXO}, {7, 14, 4, 3, CORPO}, {7, 15, 4, 1, REFLEXO}};

template <size_t N>
void drawPecas(Arduino_Canvas *g, int x, int y, int esc, const Peca (&pecas)[N],
               const uint16_t *cores) {
    for (const Peca &p : pecas)
        g->fillRect(x + p.x * esc, y + p.y * esc, p.w * esc, p.h * esc, cores[p.cor]);
}

// (x, y) e o canto da caixa. `passo` alterna as pernas de quem roda e o pulinho de
// quem espera voce.
void drawBicho(Arduino_Canvas *g, int x, int y, int esc, const Agent &a, Estado est,
               bool passo) {
    const bool pi = a.agent == "pi";
    // Quem esta no escuro perde um pouco da cor, e quem dorme, mais.
    const int sombra = est == PARADO ? 36 : est == PRONTO ? 18 : 0;
    // Na Vila de papel ele e um recorte: antes dele, a sombra, um ponto para o lado.
    static bool recorte = false;
    if (g_tema == aj::PAPEL && !recorte && (pi || ehClaude(a))) {
        recorte = true;
        drawBicho(g, x + 1, y + 1, esc, a, est, passo);
        recorte = false;
    }
    const auto pano = [&](uint16_t c) -> uint16_t {
        return recorte ? RGB565(24, 20, 26)
               : g_stale ? MUTED : misturar(c, CALCADA, sombra, 100);
    };
    // O que ele usa na cabeca, que esta em `alto`.
    const auto vestir = [&](int alto) {
        const int yc = y + alto * esc;
        if (g_tema == aj::NATAL) {
            const uint16_t c[] = {pano(RGB565(217, 69, 63)), pano(RGB565(244, 246, 255)),
                                  pano(RGB565(165, 47, 48)), pano(NEVE_SOMBRA)};
            drawPecas(g, x, yc, esc, GORRO, c);
        } else if (g_tema == aj::ANO_NOVO) {
            const uint16_t c[] = {pano(FESTA[0]), pano(RGB565(224, 74, 142)),
                                  pano(RGB565(74, 190, 196))};
            drawPecas(g, x, yc, esc, CHAPEU, c);
        } else if (g_tema == aj::BRASA) {
            const uint16_t c[] = {pano(RGB565(150, 22, 44)), pano(RGB565(214, 56, 52))};
            drawPecas(g, x, yc, esc, FAIXA[pi], c);
            drawPecas(g, x + (pi ? 30 : 28) * esc, yc, esc, PONTAS[passo], c);
        } else if (g_tema == aj::PAPEL) {
            const uint16_t c[] = {pano(FOLHA), pano(RETALHO[2]), pano(RGB565(190, 134, 192))};
            drawPecas(g, x, yc, esc, ABAFADOR[pi], c);
            const uint16_t la[] = {pano(RETALHO[0]), pano(FOLHA)};
            if (!pi && est != PARADO) drawPecas(g, x, yc, esc, CACHECOL, la);
        }
    };
    if (!pi && !ehClaude(a)) {
        // As outras CLIs nao tem bicho: entram com o icone, que da o pulinho.
        const provedores::Icone ic = provedores::iconeDe(a.agent);
        const uint16_t cor = viva(provedores::corDe(a.agent));
        drawIconeProvedor(g, x + (16 - ic.w) * esc, y + (22 - ic.h * 2) * esc - passo, ic,
                          misturar(cor, CALCADA, sombra, 100),
                          RGB565(28, 32, 64), 2 * esc);
        return;
    }
    uint16_t cores[] = {
        pi ? RGB565( 90, 169, 207) : RGB565(224, 127,  93),
        pi ? RGB565(147, 208, 236) : RGB565(246, 166, 132),
        pi ? RGB565( 54, 120, 154) : RGB565(176,  87,  59),
        pi ? RGB565( 13,  31,  42) : RGB565( 32,  18,  15), RGB565(255, 243, 234)};
    if (g_stale) {
        cores[CORPO]  = cores[REFLEXO] = MUTED;
        cores[SOMBRA] = misturar(MUTED, BG, 40, 100);
    } else {
        for (int i = CORPO; i <= SOMBRA; i++)
            cores[i] = misturar(cores[i], RGB565(43, 53, 84), sombra, 100);
    }
    if (recorte) for (uint16_t &c : cores) c = pano(c);
    if (est == PARADO) {
        if (pi) drawPecas(g, x, y, esc, PI_DORME, cores);
        else    drawPecas(g, x, y, esc, CLAUDE_DORME, cores);
        vestir(pi ? 8 : 7);
        return;
    }

    const auto rect = [&](int rx, int ry, int w, int h, int cor) {
        g->fillRect(x + rx * esc, y + ry * esc, w * esc, h * esc, cores[cor]);
    };
    if (est == ESPERA && passo) y -= esc;
    // Andando, metade das pernas sai do chao.
    const auto perna = [&](int i) { return est == RODA && i % 2 != passo ? 2 : 0; };
    if (pi) {
        for (int i = 0; i < 2; i++) {
            const int px = i ? 19 : 8, h = 12 - perna(i);
            rect(px, 10, 5, h, CORPO);
            rect(px, 10, 1, h, REFLEXO);
            rect(px, 8 + h, 5, 2, SOMBRA);
            if (i) rect(24, 6 + h, 2, 4, SOMBRA);
        }
    } else {
        const int px[] = {6, 10, 20, 24};
        for (int i = 0; i < 4; i++) rect(px[i], 16, 2, 6 - perna(i), SOMBRA);
    }
    if (est == RODA && passo) y -= esc;
    if (pi) {
        drawPecas(g, x, y, esc, PI_, cores);
        if (est == ESPERA) drawPecas(g, x, y, esc, PI_ACENO, cores);
    } else {
        drawPecas(g, x, y, esc, CLAUDE, cores);
        if (est == ESPERA) drawPecas(g, x, y, esc, CLAUDE_ACENO, cores);
        else               drawPecas(g, x, y, esc, CLAUDE_BRACO, cores);
    }
    const int ey = pi ? 4 : 5;
    for (int ex : {pi ? 9 : 8, pi ? 21 : 22}) {
        if (est == PRONTO) {             // de olho fechado, sorrindo
            rect(ex - 1, ey + 1, 1, 1, OLHO);
            rect(ex, ey, 2, 1, OLHO);
            rect(ex + 2, ey + 1, 1, 1, OLHO);
        } else {
            rect(ex, ey, 2, 4, OLHO);
            if (g_tema == aj::BRASA)
                g->fillRect(x + ex * esc, y + (ey + 1) * esc, 2 * esc, 2 * esc,
                            viva(RGB565(255, 190, 84)));
            else
                rect(ex, ey, 1, 1, BRILHO);
        }
    }
    vestir(1);
}

// ---- A placa e as etiquetas ----
// Uma etiqueta; devolve a largura.
int etiqueta(Arduino_Canvas *g, int x, int y, const std::string &t, uint16_t fundo,
             uint16_t cor) {
    const int w = (int)t.size() * 6 + 5;
    g->fillRoundRect(x, y, w, 10, 3, fundo);
    escrever(g, x + 3, y + 1, t, cor);
    return w;
}

// O sinal de concluido.
const Peca VISTO[] = {{0, 3, 1, 2, CORPO}, {1, 4, 1, 2, CORPO}, {2, 5, 1, 2, CORPO},
                      {3, 4, 1, 2, CORPO}, {4, 3, 1, 2, CORPO}, {5, 2, 1, 2, CORPO},
                      {6, 1, 1, 2, CORPO}, {7, 0, 1, 2, CORPO}};

// O nome em maiusculas na placa, e embaixo o que vier centrado por quem chama. Com
// `luz` ela e um letreiro aceso por dentro: o de quem trabalha, com um brilho que o
// atravessa; o de quem terminou, quieto e com o sinal de concluido.
void drawPlaca(Arduino_Canvas *g, const Lote &l, std::string nome, uint16_t cNome,
               uint16_t borda, const Tema *luz, bool app) {
    const int x = l.x + l.margem, y = l.y + l.chao + 5, w = l.w - 2 * l.margem;
    const int icone = app ? APP_L + 1 : 0;
    g->fillRect(l.larga ? l.x + l.poste : l.x + l.w / 2, y - 1, 2, 1, RGB565(58, 64, 96));
    g->fillRoundRect(x, y, w, 13, 3, borda);
    if (!luz) g->fillRoundRect(x + 1, y + 1, w - 2, 11, 2, RGB565(25, 32, 60));
    const bool anda  = luz && luz != &TEMAS[PRONTO];
    const int  visto = luz && !anda && w >= 60 ? 12 : 0;
    const int  brilho = (int)(millis() % 2200) * (w + 40) / 2200 - 16;
    for (int j = 0; luz && j < 11; j++) {
        const int canto = j % 10 == 0;
        // O verde e escuro, com a letra branca: claro, ele disputaria com quem roda.
        const uint16_t base = anda ? luz->lampada : RGB565(24, 116, 66);
        const uint16_t cor = j < 5 ? misturar(base, FG, (anda ? 9 : 5) * (5 - j), 100)
                                   : misturar(base, CALCADA, 4 * (j - 5), 100);
        g->drawFastHLine(x + 1 + canto, y + 1 + j, w - 2 - 2 * canto, cor);
        for (int k = -4; anda && k <= 4; k++) {
            const int bx = brilho - j / 2 + k;
            if (bx > 1 && bx < w - 2)
                g->drawPixel(x + bx, y + 1 + j, misturar(cor, NEVE, 75 - 15 * abs(k), 100));
        }
    }
    if (app) drawIconeApp(g, x, y);
    drawMonte(g, x + 3 + icone, y + 1, w - 6 - icone, 2, !luz);
    for (char &c : nome) c = toupper((unsigned char)c);
    const int livre = w - icone - visto, cabe = (livre - 4) / 7;
    if ((int)nome.size() > cabe) nome.resize(cabe);
    escreverNegrito(g, x + icone + (livre - (int)nome.size() * 7 + 1) / 2, y + 3, nome, cNome);
    if (visto) drawPecas(g, x + w - 12, y + 3, 1, VISTO, &cNome);
}

void escreverNoMeio(Arduino_Canvas *g, const Lote &l, const std::string &t, uint16_t cor) {
    escrever(g, l.x + (l.w - (int)t.size() * 6 + 1) / 2, l.y + l.chao + 20, t, cor);
}

// Ha quanto tempo ele esta nisso, em corpo 2, dentro de `larg` pixels a partir de `x`.
void drawTempo(Arduino_Canvas *g, int x, int y, int larg, const std::string &tempo,
               uint16_t cor, bool noMeio) {
    const TurnoGrande t = turnoGrande(tempo, larg);
    if (noMeio) x += (larg - t.larg) / 2;
    g->setTextSize(2);
    escrever(g, x, y, t.cabeca, cor);
    if (t.corpo) {
        g->setTextSize(t.corpo);
        escrever(g, x + 12 * (int)t.cabeca.size(), y + 7 * (2 - t.corpo), t.resto, cor);
    }
    g->setTextSize(1);
}

void drawEtiquetas(Arduino_Canvas *g, const Lote &l, const Agent &a, bool apagada) {
    const int w = l.w - 8;
    // O modelo inteiro vale mais que o esforco por extenso: "Hi" ainda diz qual e.
    std::string modelo = modeloNoChip(modeloDe(a), 40), esforco = a.effort;
    const auto soma = [&] {
        return (int)modelo.size() * 6 + 5 +
               (esforco.empty() ? 0 : (int)esforco.size() * 6 + 8);
    };
    if (soma() > w) esforco = effortCurto(esforco);
    if (soma() > w) modelo = modeloNoChip(modelo, (int)modelo.size() - (soma() - w + 5) / 6);
    // O corte e por palavra, e as vezes sobra lugar para o esforco inteiro de volta.
    const std::string curto = esforco;
    esforco = a.effort;
    if (soma() > w) esforco = curto;
    const int y = l.y + l.chao + 19;
    int x = l.x + (l.w - soma()) / 2;
    x += etiqueta(g, x, y, modelo, apagada ? RGB565(36, 43, 73) : RGB565(42, 50, 86),
                  viva(apagada ? RGB565(190, 199, 226) : RGB565(219, 226, 255))) + 3;
    if (!esforco.empty())
        etiqueta(g, x, y, esforco, apagada ? RGB565(60, 50, 27) : RGB565(74, 59, 23),
                 viva(apagada ? RGB565(208, 180, 92) : RGB565(240, 204, 92)));
}

// O poste e a lampada, cada tema com o seu: bengala doce, dourado, bambu com lanterna e
// madeira. A cor da lampada e sempre a do estado.
void drawPoste(Arduino_Canvas *g, const Lote &l, const Tema &t, bool lampada, bool luz) {
    static const uint16_t FERRO = RGB565(58, 64, 96);
    // A cor de baixo e a de cima de cada anel do poste, e a do braco.
    static const uint16_t PINTURA[aj::TEMAS_TELA][3] = {
        {}, {FERRO, FERRO, FERRO},
        {RGB565(233, 237, 248), RGB565(217,  69, 63), FERRO},
        {RGB565(196, 132,  48), RGB565(255, 206, 92), FERRO},
        {RGB565( 64,  44,  36), RGB565(150, 112, 74), RGB565(130, 94, 62)},
        {RGB565(168, 122,  80), RGB565(168, 122, 80), RGB565(146, 104, 68)}};
    const uint16_t *p = PINTURA[g_tema];
    const auto cor = [&](uint16_t c) {
        return c == FERRO ? c : misturar(c, RGB565(27, 33, 62), luz ? 0 : 55, 100);
    };
    const int x = l.x + l.poste, y = l.y + l.topo;
    const uint16_t cl = lampada ? t.lampada : TEMAS[PARADO].lampada;
    const uint16_t branco = RGB565(255, 246, 230);
    for (int j = 1; j < l.chao - l.topo; j++) {
        const bool no = g_tema == aj::BRASA ? j % 7 == 0 : j / 2 % 2;
        g->drawFastHLine(x, y + j, 2, cor(p[no == (g_tema != aj::BRASA)]));
    }
    g->fillRect(x - 9, y, 11, 2, cor(p[2]));
    drawMonte(g, x - 9, y, 11, 1, !luz);
    if (g_tema == aj::BRASA) {
        const uint16_t aro = RGB565(50, 20, 24);
        g->fillRoundRect(x - 10, y + 2, 8, 7, 2, cl);
        g->drawFastHLine(x - 8, y + 2, 4, aro);
        g->drawFastHLine(x - 8, y + 8, 4, aro);
        if (luz) g->fillRect(x - 7, y + 4, 2, 3, branco);
        return;
    }
    if (g_tema == aj::PAPEL) {
        for (int k = 0; k < 3; k++) g->drawFastHLine(x - 8 - k, y + 2 + k, 4 + 2 * k, cl);
        if (luz) g->drawFastHLine(x - 8, y + 5, 4, branco);
        return;
    }
    if (g_tema == aj::ANO_NOVO) {          // a estrela na ponta
        g->fillRect(x, y - 3, 2, 2, cor(RGB565(255, 232, 160)));
        g->drawFastHLine(x - 1, y - 2, 4, cor(RGB565(255, 232, 160)));
    }
    g->fillRect(x - 10, y + 2, 8, 2, cl);
    if (luz) g->fillRect(x - 9, y + 4, 6, 1, branco);
}

// O que um agente desenha no lote dele, por cima do fundo. `soAnda` e o quadro de
// animacao de quem esta aceso: o bicho, a luz, o letreiro e o tempo, sobre o que ja esta
// na tela.
void drawAgente(Arduino_Canvas *g, Fundo &f, const Agent &a, bool soAnda) {
    const Lote  &l     = f.l;
    const Estado est   = estadoDe(a);
    const Tema  &t     = *f.t;
    const bool   aceso = f.forca > 0;
    const bool   letreiro = est != PARADO && !g_stale;      // terminou tambem tem placa
    const bool   passo = aceso && millis() / (est == RODA ? 300 : 550) % 2;
    const std::string tempo =
        formatTurno(est == RODA || est == ESPERA ? a.turnoS : a.stateAgeS);
    // Ao lado do poste, ou embaixo da placa no lote estreito.
    const int xTempo = l.larga ? l.poste + 6 : 1, wTempo = l.w - xTempo - 1;
    const int yTempo = l.larga ? l.texto + l.passo : l.chao + 19;
    // Branco e o tempo correndo de quem esta ativo; verde, ha quanto tempo terminou.
    const uint16_t verde  = TEMAS[PRONTO].palavra;
    const uint16_t cTempo = viva(est == PRONTO ? verde
                                 : est == PARADO ? misturar(verde, CALCADA, 42, 100) : FG);

    if (soAnda) {
        // O que ele veste passa da cabeca.
        const int altura = (g_tema == aj::NORMAL ? 23 : 30) * l.esc;
        const int alto = std::max(0, std::min(l.topo, l.chao - altura));
        const int x0 = std::min(2, l.bicho);
        f.pintar(g, x0, alto, l.poste + 2 - x0, l.chao - alto);
        f.pintar(g, xTempo, yTempo, wTempo, 14);
    }
    drawPoste(g, l, t, letreiro, aceso);
    drawBicho(g, l.x + l.bicho, l.y + l.chao - 22 * l.esc, l.esc, a, est, passo);
    drawMonte(g, l.x + 1, l.y + l.chao, l.poste - 1, 2, !aceso);
    drawTempo(g, l.x + xTempo, l.y + yTempo, wTempo, tempo, cTempo, !l.larga);
    if (est == ESPERA && !l.larga) {     // no lote apertado ele fica sobre o bicho
        const uint16_t aviso[] = {viva(RGB565(255, 111, 105)), RGB565(255, 255, 255)};
        drawPecas(g, l.x + (l.w < 56 ? 4 : l.poste + 5), l.y + (l.w < 56 ? 0 : 2), 1,
                  BALAO, aviso);
    }
    // O nome so tem cor em quem chegou agora e em quem e da outra maquina. No letreiro
    // ele e preto, ou branco no verde de quem terminou, e o de fora continua roxo.
    const uint16_t cNome =
        !letreiro      ? viva(a.novo ? LARANJA : deFora(a) ? ROXO_PC2 : RGB565(184, 192, 216))
        : est == PRONTO ? (deFora(a) ? RGB565(216, 192, 255) : RGB565(255, 255, 255))
                        : (deFora(a) ? RGB565(78, 20, 116) : RGB565(12, 8, 10));
    const auto placa = [&] {
        drawPlaca(g, l, a.repo.empty() ? "-" : a.repo, cNome,
                  letreiro ? t.borda : TEMAS[PARADO].borda, letreiro ? &t : nullptr, a.app);
    };
    if (soAnda) { placa(); return; }

    const uint16_t sono[] = {viva(RGB565(214, 224, 250)), viva(RGB565(160, 172, 208))};
    if (est == PARADO)
        drawPecas(g, l.x + l.poste - 8 * l.esc, l.y + l.chao - 19 * l.esc, 1, ZZZ, sono);
    if (l.larga) escrever(g, l.x + xTempo, l.y + l.texto, t.nome, viva(t.palavra));

    // O meio-fio e o contexto, e o unico lugar dele aqui: um tubo, com o brilho em cima.
    const int bx = l.x + l.margem, by = l.y + l.chao, larg = l.w - 2 * l.margem;
    const auto tubo = [&](int w, uint16_t cor, int brilho) {
        g->fillRoundRect(bx, by, w, 4, 1, cor);
        g->drawFastHLine(bx + 1, by, w - 2, misturar(cor, FG, brilho, 100));
    };
    tubo(larg, aceso ? RGB565(34, 38, 58) : RGB565(40, 46, 72), 0);
    if (a.hasContext && a.contextPct > 0)
        tubo(std::max(4, larg * std::min(a.contextPct, 100) / 100),
             misturar(CALCADA, colorOf(a.level), aceso ? 100 : 65, 100), aceso ? 45 : 15);
    placa();
    if (l.larga) drawEtiquetas(g, l, a, !aceso);
}

// A luz agora, em %: so quem roda ou espera voce tem, e a de quem roda respira.
int forcaDe(Estado est) {
    if (g_stale || (est != RODA && est != ESPERA)) return 0;
    return est == ESPERA ? 100 : 72 + 28 * abs((int)(millis() % 2400) - 1200) / 1200;
}

// Quem mora em cada lote. Ha um lote a mais que gente quando sobrou agente.
struct Bairro {
    std::vector<int> quem;
    RuasGeo          geo;
    Bairro(const Status &s, bool emPe)
        : quem(grupos::agentesEmCena(s.agents, LOTES_MAX)),
          geo(ruasDosAgentes((int)s.agents.size(), emPe)) {}
    Lote lote(size_t i) const { return Lote(geo.lotes[i], geo.ruas[0].x, geo.esc); }

    // O fundo de cada lote, na ordem deles, e depois o pedaco de rua sem ninguem.
    std::vector<Fundo> fundos(const Status &s) const {
        std::vector<Fundo> v;
        for (size_t i = 0; i < geo.lotes.size(); i++) {
            const Estado est = i < quem.size() ? estadoDe(s.agents[quem[i]]) : PARADO;
            v.emplace_back(lote(i), TEMAS[est], forcaDe(est));
        }
        for (const Alvo &r : geo.ruas) {
            int fim = r.x;
            for (const Alvo &c : geo.lotes)
                if (c.y == r.y) fim = c.x + c.w;
            if (fim >= r.x + r.w) continue;
            Lote vazio({fim, r.y, r.x + r.w - fim, r.h}, r.x, geo.esc);
            vazio.larga = false;
            v.emplace_back(vazio, TEMAS[PARADO], 0);
        }
        return v;
    }
};

// O quadro de animacao, sobre os `fundos` de agora. Devolve onde o que se mexe termina —
// a direita deitado, o pe em pe —, que e ate onde ele tem de ser enviado.
int animarAgentes(Arduino_Canvas *g, const Status &s, const Bairro &b,
                  std::vector<Fundo> &fundos) {
    int fim = 0;
    g->setTextSize(1);        // o cabecalho deixa outro corpo
    for (size_t i = 0; i < b.quem.size(); i++) {
        if (!fundos[i].forca) continue;
        const Lote &l = fundos[i].l;
        drawAgente(g, fundos[i], s.agents[b.quem[i]], true);
        darVolta(g, fundos[i], i);
        fim = std::max(fim, display::retrato() ? l.y + l.h : l.x + l.w);
    }
    return fim;
}

void drawLua(Arduino_Canvas *g, int cx, int cy, int r) {
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            const float mx = dx - r * 0.6f, my = dy + r * 0.36f;
            if (dx * dx + dy * dy > r * (r + 0.6f)) continue;
            if (g_tema == aj::BRASA)
                g->drawPixel(cx + dx, cy + dy, viva(misturar(
                    RGB565(255, 176, 92), RGB565(196, 60, 40), (dy + r) * 50 / r, 100)));
            else if (mx * mx + my * my > r * r * 0.78f)
                g->drawPixel(cx + dx, cy + dy, viva(RGB565(240, 236, 216)));
        }
}

void drawSessoes(Arduino_Canvas *g, const Status &s) {
    const bool emPe = display::retrato();
    if (s.agents.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(emPe ? 2 : 1);
        g->setCursor(emPe ? 26 : 14, emPe ? 240 : 226);
        g->print(emPe ? "-" : "nenhuma sessao ativa");
        return;
    }

    const Bairro b(s, emPe);
    g->setTextSize(1);
    std::vector<Fundo> fundos = b.fundos(s);
    for (Fundo &f : fundos) f.pintar(g, 0, 0, f.l.w, f.l.h);
    // Ela so aparece se o canto do ultimo lote estiver livre: com menos de 110 px o texto
    // ao lado do poste chega ate la, e com menos de 70, o poste ou o balao.
    const Alvo &r = b.geo.ruas[0];
    const int lua = b.geo.esc == 2 ? 8 : 5, lw = b.geo.lotes[0].w;
    if (lw >= 110 || (lw >= 70 && !loteLargo(lw))) drawLua(g, r.x + r.w - 2 * lua, r.y + lua + 3, lua);

    for (size_t i = 0; i < b.quem.size(); i++) {
        drawAgente(g, fundos[i], s.agents[b.quem[i]], false);
        darVolta(g, fundos[i], i);
    }
    if (b.quem.size() == s.agents.size()) return;

    const Lote l = b.lote(b.quem.size());
    drawPoste(g, l, TEMAS[PARADO], false, false);
    drawPlaca(g, l, "+" + std::to_string(s.agents.size() - b.quem.size()), viva(CLARO),
              TEMAS[PARADO].borda, nullptr, false);
    escreverNoMeio(g, l, "agentes", MUTED);
}

// ---- O enfeite que se mexe ----
// O que cai, quem cruza o rodape e o varal do cabecalho, so na tela nova.
bool g_neva = false;             // a tela no ar tem enfeite se mexendo

const Peca LUVA[]  = {{1, 1, 5, 4, CORPO}, {6, 3, 2, 3, CORPO}, {1, 5, 5, 2, REFLEXO}};
const Peca MEIA[]  = {{1, 1, 3, 6, CORPO}, {1, 6, 6, 3, CORPO}, {1, 1, 3, 1, REFLEXO}};
const Peca TOUCA[] = {{1, 2, 6, 2, CORPO}, {0, 4, 8, 2, CORPO}, {3, 0, 2, 2, REFLEXO},
                      {0, 6, 8, 1, REFLEXO}};
const Peca TIRA[]  = {{0, 0, 3, 3, CORPO}, {2, 3, 3, 3, CORPO}, {0, 6, 3, 3, CORPO},
                      {2, 9, 3, 2, CORPO}};

// O que pende de um fio em `y`: luzes, bandeirinhas com o ano, lanternas ou a roupa de
// inverno. So as luzes piscam, e piscando so troca a cor do que ja e luz: a neve do anel,
// que passa na frente, fica.
void drawVaral(Arduino_Canvas *g, int y, bool pisca) {
    if (g_tema == aj::NORMAL || (pisca && g_tema != aj::NATAL)) return;
    static const uint16_t LUZES[] = {RGB565(255, 111, 105), RGB565(255, 209, 102),
                                     RGB565( 95, 208, 138), RGB565(111, 184, 255)};
    static const uint16_t FIOS[aj::TEMAS_TELA] = {
        0, 0, RGB565(58, 69, 104), RGB565(120, 100, 70), RGB565(150, 118, 78), FOLHA_SOMBRA};
    uint16_t *fb = g->getFramebuffer();
    const int larg = display::telaW() - 2 * R_MARG, vaos = larg / 37;
    const auto fio = [&](int i) {
        const int u = i * vaos % larg;
        return y + 10 * u / larg * (larg - u) / larg;
    };
    for (int i = 0; !pisca && i < larg; i++) {
        g->drawPixel(R_MARG + i, fio(i), FIOS[g_tema]);
        if (g_tema == aj::BRASA)           // a corda e torcida
            g->drawPixel(R_MARG + i, fio(i) + 1,
                         i / 2 % 2 ? RGB565(96, 70, 46) : RGB565(206, 170, 116));
    }
    for (int n = 0; g_tema == aj::NATAL && n < vaos * 3; n++) {
        const int x = R_MARG + larg * n / (vaos * 3) + larg / (vaos * 6);
        const uint16_t cor = LUZES[n % 4], fraca = misturar(BG, cor, 30, 100);
        const bool acesa = (millis() / 700 + n) % 2;
        for (int k = 0; k < 12; k++) {
            uint16_t &p = fb[posNoQuadro(x - 1 + k % 3, y + 2 + n % 3 % 2 + k / 3)];
            if (!pisca || p == cor || p == fraca) p = acesa ? cor : fraca;
        }
    }
    const auto ponto = [&](int n, int quantos) { return larg * (2 * n + 1) / (2 * quantos); };
    if (g_tema == aj::ANO_NOVO) {
        const int meio = display::retrato() ? 132 : 198;      // entre os dois aneis
        for (int n = 0; n < vaos * 4; n++) {
            const int i = ponto(n, vaos * 4), x = R_MARG + i;
            for (int j = 0; abs(x - meio) >= 36 && j < 5; j++)
                g->drawFastHLine(x - 2 + j / 2, fio(i) + 1 + j, 5 - j / 2 * 2, FESTA[n % 4]);
        }
        // Em dezembro, o ano que vem. Sem hora, nao ha ano para escrever.
        struct tm tm;
        if (!calendarioDe(hora::agoraLocal(), tm)) return;
        const std::string ano = std::to_string(1900 + tm.tm_year + (tm.tm_mon == 11));
        g->setTextSize(1);
        for (int k = 0; k < 4; k++) {
            const int x = meio - 31 + k * 16, yp = fio(x - R_MARG) + 1 + k % 2;
            g->fillRect(x, yp, 14, 13, FESTA[k % 2 ? 3 : 0]);
            g->drawFastHLine(x + 1, yp + 13, 12, misturar(FESTA[0], BG, 50, 100));
            escreverNegrito(g, x + 4, yp + 3, ano.substr(k, 1), RGB565(44, 20, 52));
        }
    }
    for (int n = 0; g_tema == aj::BRASA && n < vaos; n++) {
        const int i = ponto(n, vaos), x = R_MARG + i, yp = fio(i) + 2;
        static const uint16_t PAPEL[] = {RGB565(238, 228, 214)};
        if (n % 2) { drawPecas(g, x - 2, yp, 1, TIRA, PAPEL); continue; }
        g->fillRoundRect(x - 4, yp + 1, 9, 8, 2, RGB565(226, 72, 48));
        g->drawFastHLine(x - 2, yp, 5, RGB565(60, 20, 24));
        g->drawFastHLine(x - 2, yp + 9, 5, RGB565(60, 20, 24));
        g->fillRect(x - 1, yp + 3, 3, 4, RGB565(255, 206, 128));
    }
    for (int n = 0; g_tema == aj::PAPEL && n < vaos * 2; n++) {
        const int i = ponto(n, vaos * 2), x = R_MARG + i - 3, yp = fio(i);
        const uint16_t c[] = {RETALHO[n % 3], n % 3 ? FOLHA : misturar(RETALHO[0], BG, 45, 100)};
        if (n % 3 == 0)      drawPecas(g, x, yp, 1, LUVA, c);
        else if (n % 3 == 1) drawPecas(g, x, yp, 1, MEIA, c);
        else                 drawPecas(g, x, yp, 1, TOUCA, c);
        g->drawFastVLine(x + 3, yp - 1, 3, RGB565(196, 150, 92));      // o pregador
    }
}

// Quem cruza o rodape deitado, a partir da turma: o Claude de treno, com duas renas.
enum { PELE, PELE_LUZ, PRETO, BRANCO, VERMELHO, VINHO, OURO, RENA_, CHIFRE, CORDA, NARIZ };
const Peca TRENO[] = {
    {4, 1, 7, 2, VERMELHO}, {10, 2, 3, 1, VERMELHO}, {12, 2, 2, 2, BRANCO},
    {3, 3, 10, 2, BRANCO}, {6, 7, 1, 2, PRETO}, {10, 7, 1, 2, PRETO},
    {1, 13, 15, 1, VINHO}, {0, 8, 2, 5, VERMELHO}, {1, 11, 16, 3, VERMELHO},
    {16, 9, 2, 4, VERMELHO}, {3, 5, 11, 1, PELE_LUZ}, {3, 5, 11, 7, PELE},
    {0, 15, 19, 1, OURO}, {19, 14, 1, 1, OURO}, {4, 14, 1, 1, OURO}, {12, 14, 1, 1, OURO}};
const Peca RENA[] = {
    {9, 6, 1, 1, PRETO}, {0, 9, 8, 3, RENA_}, {-1, 9, 1, 1, BRANCO}, {7, 6, 2, 4, RENA_},
    {8, 6, 3, 2, RENA_}, {6, 3, 1, 3, CHIFRE}, {8, 3, 1, 3, CHIFRE}, {5, 3, 1, 1, CHIFRE},
    {9, 3, 1, 1, CHIFRE}, {0, 12, 1, 2, CHIFRE}, {2, 12, 1, 2, CHIFRE},
    {5, 12, 1, 2, CHIFRE}, {7, 12, 1, 2, CHIFRE}};

// O Claude em cima de um foguete; correndo, com a faixa na testa; e no bondinho.
const Peca FOGUETE[] = {
    {15, 0, 5, 1, OURO}, {13, 1, 9, 1, VERMELHO}, {15, 4, 1, 2, PRETO}, {19, 4, 1, 2, PRETO},
    {12, 2, 11, 1, PELE_LUZ}, {12, 2, 11, 7, PELE}, {31, 10, 2, 4, OURO}, {33, 11, 2, 2, OURO},
    {11, 9, 4, 6, BRANCO}, {19, 9, 4, 6, BRANCO}, {27, 9, 4, 6, BRANCO},
    {7, 9, 24, 6, VERMELHO}, {3, 7, 4, 2, VINHO}, {3, 15, 4, 2, VINHO}, {3, 10, 4, 4, VINHO}};
const Peca CORREDOR[] = {
    {5, 7, 1, 2, OURO}, {9, 7, 1, 2, OURO}, {0, 4, 11, 1, VERMELHO}, {0, 5, 11, 1, VINHO},
    {-3, 4, 3, 1, VERMELHO}, {-6, 5, 4, 1, VERMELHO}, {0, 3, 11, 1, PELE_LUZ}, {0, 6, 11, 6, PELE}};
const Peca BONDINHO[] = {
    {11, 1, 1, 3, CORDA}, {8, 7, 1, 2, PRETO}, {13, 7, 1, 2, PRETO}, {5, 6, 13, 1, PELE_LUZ},
    {5, 7, 13, 5, PELE}, {2, 4, 19, 1, BRANCO}, {3, 5, 17, 7, CHIFRE}, {4, 13, 15, 1, BRANCO},
    {1, 5, 21, 11, OURO}, {1, 16, 21, 1, RENA_}};

void passarAlguem(uint16_t *fb) {
    static const uint16_t CORES[] = {
        RGB565(224, 127,  93), RGB565(246, 166, 132), RGB565( 32,  18,  15),
        RGB565(244, 246, 255), RGB565(217,  69,  63), RGB565(165,  47,  48),
        RGB565(242, 193,  78), RGB565(185, 138,  90), RGB565(138,  99,  60),
        RGB565(107,  90,  74), RGB565(255,  77,  71)};
    // Quanto cada um ocupa, com o rastro, e em quantos ms atravessa.
    static const struct { int larg, ms; } QUEM[aj::TEMAS_TELA] = {
        {}, {}, {58, 11000}, {60, 7600}, {36, 6800}, {26, 14000}};
    const int LARG = QUEM[g_tema].larg, ini = 16 + clawd::crewW();
    const int volta = SCREEN_W - ini + LARG, agora = millis() % QUEM[g_tema].ms;
    const int x = ini - LARG + agora * volta / QUEM[g_tema].ms;
    const int y = 269 + millis() / 500 % 2;
    const auto ponto = [&](int px, int py, uint16_t cor) {
        if (px >= ini && px < SCREEN_W) enfeitar(fb, px, py, cor, BG);
    };
    // O de cima primeiro: cada ponto fica com quem chegou antes. `some` o apaga, em %.
    const auto peca = [&](int ox, const Peca &p, int some = 0) {
        for (int i = 0; i < p.w; i++)
            for (int j = 0; j < p.h; j++)
                ponto(x + ox + p.x + i, y + p.y + j, misturar(CORES[p.cor], BG, some, 100));
    };
    if (g_tema == aj::ANO_NOVO) {
        for (const Peca &p : FOGUETE) peca(24, p);
        for (int k = 0; k < 26; k++) {     // as faiscas, mais frias quanto mais longe
            const uint32_t s = sorteio(k, millis() / 90);
            const int d = s % 30;
            if ((int)(s >> 5) % 100 < 100 - d * 5 / 2)
                ponto(x + 26 - d, y + 11 + (int)(s >> 8) % (3 + d / 4) - d / 8,
                      d < 8 ? RGB565(255, 246, 214) : d < 16 ? FESTA[0] : RGB565(255, 140, 62));
        }
        return;
    }
    if (g_tema == aj::BRASA) {             // ele deixa dois vultos atras
        for (int k = 0; k < 3; k++) {
            for (const Peca &p : CORREDOR) peca(25 - 10 * k, p, k ? 50 + 15 * k : 0);
            const int8_t passada = millis() / 110 % 3;
            peca(25 - 10 * k, {(int8_t)(1 - passada), 12, 2, 3, CHIFRE}, k ? 50 + 15 * k : 0);
            peca(25 - 10 * k, {(int8_t)(8 + passada), 12, 2, 3, CHIFRE}, k ? 50 + 15 * k : 0);
        }
        return;
    }
    if (g_tema == aj::PAPEL) {
        for (const Peca &p : BONDINHO) peca(0, p);
        for (int i = ini; i < SCREEN_W; i++) ponto(i, y, RGB565(120, 116, 110));
        return;
    }
    for (const Peca &p : TRENO) peca(0, p);
    peca(44, {11, 7, 1, 1, NARIZ});
    peca(28, {11, 7, 1, 1, CHIFRE});
    for (int ox : {28, 44}) {
        for (const Peca &p : RENA) peca(ox, p);
        // O galope: duas patas de cada vez tocam o chao.
        for (int k = millis() / 300 % 2; k < 4; k += 2)
            peca(ox, {(int8_t)(k * 5 / 2), 14, 1, 1, CHIFRE});
    }
    peca(0, {18, 10, 34, 1, CORDA});
}

// Onde ha texto solto no fundo da tela a neve nao cai: entre as letras ela vira acento.
const Alvo CALMA_DEITADO[] = {
    {12, 8, 182, 30}, {296, 2, 172, 38}, {34, 92, 100, 54}, {260, 92, 100, 54},
    {158, 98, 64, 42}, {384, 98, 66, 42}, {88, 192, 32, 10}, {366, 192, 28, 10},
    {294, 272, 158, 32}};
const Alvo CALMA_EM_PE[] = {
    {12, 6, 294, 32}, {30, 143, 58, 24}, {174, 143, 58, 24}, {100, 138, 56, 36},
    {244, 138, 66, 36}, {56, 206, 34, 11}, {238, 206, 28, 11}, {110, 458, 100, 18},
    {220, 458, 90, 18}};

// Os seis losangos da iris, uma volta a cada 24 s.
void girarIris(uint16_t *fb) {
    for (const Iris &o : g_iris) {
        const float meio = o.r2 > 40 ? o.r2 - 5.5f : o.r2 - 3.5f;
        const int   lado = o.r2 > 40 ? 4 : 2;
        for (int n = 0; n < 6; n++) {
            const float a = (millis() % 24000 / 4000.0f + n) * (float)M_PI / 3;
            const int ci = lroundf(meio * cosf(a)), cj = lroundf(meio * sinf(a));
            for (int dj = -lado; dj <= lado; dj++)
                for (int di = -lado; di <= lado; di++) {
                    const int m = abs(di) + abs(dj);
                    const uint16_t atras = corDaIris(ci + di, cj + dj, o.r2);
                    if (m <= lado && atras != BG)
                        enfeitar(fb, o.cx + ci + di, o.cy + cj + dj,
                                 m < 2 ? RGB565(255, 206, 128) : RGB565(20, 6, 12), atras);
                }
        }
    }
}

// O que cai, ou sobe, atras de tudo. O lugar de cada um sai do relogio, sem estado nenhum:
// um quadro perdido nao o atrasa.
void nevar(Arduino_Canvas *g, std::vector<Fundo> &fundos) {
    uint16_t *fb = g->getFramebuffer();
    const bool emPe = display::retrato();
    const int  W = display::telaW(), H = display::telaH();
    // O papel anda aos pulos, como em animacao quadro a quadro.
    const uint32_t t = g_tema == aj::PAPEL ? millis() / 260 * 260 : millis();
    if (!emPe && !g_stale && clawd::crewW()) passarAlguem(fb);
    girarIris(fb);

    const auto cair = [&](int x, int y, uint16_t cor) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        for (Fundo &f : fundos) {
            const int i = x - f.l.x, j = y - f.l.y;
            if (i < 0 || i >= f.l.w || j < 0 || j >= f.l.h) continue;
            f.coluna(i);
            if (j < f.l.chao && !f.atrasDoTexto(j)) enfeitar(fb, x, y, cor, f.cor(j));
            return;
        }
        for (const Alvo &a : emPe ? CALMA_EM_PE : CALMA_DEITADO)
            if (dentro(a, x, y)) return;
        enfeitar(fb, x, y, cor, BG);
    };
    // Uma camada: a velocidade em decimos de px/s (negativa sobe), e quantos por 100 mil px.
    const auto camada = [&](int vel, int quantos, int semente, auto &&desenhar) {
        const int andou = (uint64_t)t * abs(vel) / 10000 % H;
        for (int n = W * H / 10000 * quantos / 10; n--;) {
            const uint32_t h = sorteio(n, semente);
            const int y = ((h >> 16) + andou) % H;
            desenhar((int)((h & 0xFFFF) % (W - 2)), vel > 0 ? y : H - 1 - y, n);
        }
    };
    const auto desvio = [&](int n) { return (int)(t / 1700 + n) % 2; };
    const auto onda   = [&](int n, int px, float ms) { return (int)lroundf(px * sinf(t / ms + n)); };
    switch (g_tema) {
    case aj::NATAL:          // longe e fraca, perto, e os flocos grandes
        camada(55, 300, 0, [&](int x, int y, int) { cair(x, y, RGB565(76, 90, 138)); });
        camada(90, 160, 1, [&](int x, int y, int n) { cair(x + desvio(n), y, RGB565(169, 186, 223)); });
        camada(140, 90, 2, [&](int x, int y, int n) {
            for (int k = 0; k < 4; k++) cair(x + desvio(n) + k % 2, (y + k / 2) % H, NEVE);
        });
        break;
    case aj::ANO_NOVO:       // poeira de ouro, e o confete virando no ar
        camada(40, 160, 0, [&](int x, int y, int n) {
            cair(x, y, (t / 300 + n) % 4 ? RGB565(112, 86, 52) : RGB565(214, 164, 82));
        });
        camada(120, 80, 1, [&](int x, int y, int n) {
            const int giro = (t / 180 + n) % 4, em = giro == 2;
            cair(x + em, y, FESTA[n % 4]);
            cair(x + em + (giro % 2 == 0), y + giro % 2, FESTA[n % 4]);
        });
        break;
    case aj::BRASA:          // fagulhas subindo, e algumas folhas caindo
        camada(-70, 130, 0, [&](int x, int y, int n) {
            cair(x + onda(n, 2, 600), y, y > H * 2 / 5 ? RGB565(168, 58, 36) : RGB565(92, 32, 34));
        });
        camada(-130, 70, 1, [&](int x, int y, int n) {
            x += onda(n, 3, 500);
            cair(x, y, (t / 150 + n) % 3 ? RGB565(255, 140, 62) : RGB565(255, 206, 128));
            if (n % 3 == 0) cair(x, y + 1, RGB565(196, 60, 40));
        });
        camada(95, 22, 3, [&](int x, int y, int n) {
            static const int8_t FOLHAS[2][6][2] = {
                {{1, 0}, {0, 1}, {1, 1}, {2, 1}, {1, 2}, {2, 0}},
                {{0, 0}, {1, 1}, {0, 1}, {2, 1}, {1, 2}, {0, 2}}};
            x += onda(n, 6, 900);
            for (const auto &p : FOLHAS[(t / 380 + n) % 2])
                cair(x + p[0], y + p[1], n % 2 ? RGB565(206, 44, 48) : RGB565(150, 26, 44));
        });
        break;
    case aj::PAPEL:          // picado de papel, de tres tamanhos
        camada(50, 140, 0, [&](int x, int y, int) { cair(x, y, RGB565(92, 98, 116)); });
        camada(95, 90, 1, [&](int x, int y, int n) {
            const int vira = (t / 520 + n) % 2;
            cair(x, y, RGB565(188, 184, 172));
            cair(x + vira, y + 1 - vira, RGB565(188, 184, 172));
        });
        camada(140, 50, 2, [&](int x, int y, int n) {
            static const int8_t PICADO[3][5][2] = {{{0, 0}, {1, 0}, {0, 1}, {1, 1}, {2, 1}},
                                                   {{1, 0}, {0, 1}, {1, 1}, {2, 0}, {1, 2}},
                                                   {{0, 0}, {1, 0}, {2, 0}, {1, 1}, {2, 1}}};
            for (const auto &p : PICADO[(t / 520 + n) % 3]) cair(x + p[0], y + p[1], FOLHA);
        });
        break;
    }
    if (g_tema != aj::ANO_NOVO) return;

    // Os fogos: nos vaos da tela deitada e, em pe, tambem no ceu de cada lote.
    struct Fogo { int x, y, raio, chao; };
    std::vector<Fogo> fogos;
    if (emPe) {
        fogos = {{160, 190, 11, 206}, {300, 125, 13, 206}};
        for (const Fundo &f : fundos)
            fogos.push_back({f.l.x + f.l.w - 26, f.l.y + 26, 20, f.l.y + f.l.chao});
    } else {
        fogos = {{198, 80, 19, 190}, {424, 74, 24, 190}, {198, 166, 17, 200},
                 {424, 166, 20, 200}, {28, 62, 15, 120}, {250, 182, 13, 202}};
    }
    for (size_t n = 0; n < fogos.size(); n++) {
        const Fogo &o = fogos[n];
        const uint32_t ciclo = 2300 + n % 3 * 400, quando = t + n * 1130;
        const uint32_t s = sorteio(n, quando / ciclo);
        const float u = (quando % ciclo) / (float)ciclo;
        const int x = o.x + (int)(s % 9) - 4, y = o.y + (int)((s >> 5) % 7) - 3;
        if (u < 0.22f) {                   // subindo
            const int yr = o.chao + (y - o.chao) * u / 0.22f;
            for (int k = 0; k < 5; k++)
                cair(x, yr + k, misturar(RGB565(255, 232, 160), BG, k * 20, 100));
            continue;
        }
        const float e = (u - 0.22f) / 0.7f;
        if (e >= 1) continue;
        const float q = o.raio * (1 - powf(1 - e, 2.4f));
        const int   fim = e > 0.6f ? (e - 0.6f) * 187 : 0;      // apagando, em %
        for (int k = 0; k < 25; k++) {     // 16 pontas por fora e 9 por dentro
            const bool fora = k < 16;
            const float a = (fora ? k / 16.0f : (k - 15.5f) / 9) * 2 * (float)M_PI;
            const float c = cosf(a), sn = sinf(a);
            for (int j = 0; j < 6; j++) {
                const float d = q * (fora ? 1 : 0.52f) - j * (1.1f - e * 0.4f);
                if (d < 1 || (e > 0.72f && (k * 3 + j + t / 120) % 3 == 0)) continue;
                cair(lroundf(x + d * c), lroundf(y + d * sn + e * e * o.raio * 0.3f),
                     misturar(misturar(FESTA[(fora ? s : s >> 3) % 4], BG, j * 15, 100), BG,
                              fim, 100));
            }
        }
    }
}

// O que se mexe na tela nova, no fim do desenho completo dela.
void drawEnfeites(Arduino_Canvas *g, const Status &s) {
    if (g_tema == aj::NORMAL) return;
    g_neva = true;
    std::vector<Fundo> fundos = Bairro(s, display::retrato()).fundos(s);
    nevar(g, fundos);
}

// ====================================================================
//  OS TEMAS DE TELA PROPRIA (Pulso, Holograma e Matriz LED)
// ====================================================================
//
// Pouca coisa na tela, e cada um com uma ideia so. O dado e o lugar dele sao os da tela de
// sempre; saem a turma, a rua, o modelo e o esforco, e o estado fica com a cor e com o
// bicho. O desenho completo monta o que e parado; `animarPropria` refaz o resto.
//
// No PULSO uma linha so atravessa os agentes, e a forma dela em cada trecho e o estado.
// No HOLOGRAMA os bichos sao luz projetada. Na MATRIZ tudo que e grande e feito de LED.
struct Tinta { uint16_t fundo, texto, fraca, trilho; };
const Tinta TINTAS[] = {
    {RGB565( 8, 12, 16), RGB565(235, 238, 242), RGB565(132, 142, 160), RGB565(40, 46, 58)},
    {RGB565( 4, 12, 20), RGB565(158, 228, 255), RGB565( 92, 142, 168), RGB565(24, 44, 62)},
    {RGB565( 6,  7,  9), RGB565(235, 238, 242), RGB565(150, 156, 168), RGB565(40, 44, 54)}};
const Tinta &tinta() { return TINTAS[g_propria - aj::PULSO]; }

// A luz de cada Estado.
uint16_t luzDe(Estado e) {
    static const uint16_t LUZ[] = {RGB565(250, 160,  88), RGB565(248,  92,  88),
                                   RGB565( 84, 212, 134), RGB565(104, 116, 148)};
    return viva(LUZ[e]);
}

std::string tempoDe(const Agent &a, Estado e) {
    return formatTurno(e == RODA || e == ESPERA ? a.turnoS : a.stateAgeS);
}

void centrar(Arduino_Canvas *g, int cx, int y, const std::string &t, uint16_t cor, int corpo) {
    g->setTextSize(corpo);
    escrever(g, cx - ((int)t.size() * 6 - 1) * corpo / 2, y, t, cor);
    g->setTextSize(1);
}

// Na DejaVu, que posiciona pela base. `cx` < 0 alinha a esquerda em -cx.
void escreverDeja(Arduino_Canvas *g, int cx, int base, const std::string &t, uint16_t cor) {
    const int x = cx < 0 ? -cx : cx - larguraDejaVu(g, t) / 2;
    g->setFont(&DejaVuSans7pt7b);
    escrever(g, x, base, t, cor);
    g->setFont();
}

// O aviso do rodape. O "ha 5s" de quando vai tudo bem fica de fora; o resto, nao.
std::string avisoProprio(const Status &s, int staleSeconds) {
    if (staleSeconds <= 0 && !s.hooksEngine && !s.viaSlave) return "";
    const std::string t = textoVetustez(s, staleSeconds, g_motivo, display::retrato());
    return t.size() > 18 ? textoVetustezCurto(s, staleSeconds) : t;
}

// Quem esta em cada lugar. Ha um lugar a mais que gente quando sobrou agente.
struct Lugares {
    std::vector<int>  quem;
    std::vector<Alvo> onde;
    int               sobra;
    explicit Lugares(const Status &s)
        : quem(grupos::agentesEmCena(s.agents, LUGARES_MAX)),
          onde(lugaresDosAgentes((int)s.agents.size(), display::retrato())),
          sobra((int)s.agents.size() - (int)quem.size()) {}
};

// O nome, o contexto como um sublinhado, e o tempo.
void drawRotulo(Arduino_Canvas *g, const Alvo &v, int y, const Agent &a, Estado e) {
    const Tinta &c = tinta();
    const int cx = v.x + v.w / 2, larg = std::min(v.w - 14, 70);
    const uint16_t luz = luzDe(e);
    std::string nome = a.repo.empty() ? "-" : a.repo.substr(0, (v.w - 4) / 7);
    for (char &k : nome) k = toupper((unsigned char)k);
    escreverNegrito(g, cx - (int)nome.size() * 7 / 2, y, nome,
                    viva(a.novo ? LARANJA : deFora(a) ? RGB565(190, 166, 240)
                         : e == PARADO ? misturar(c.texto, c.fundo, 38, 100) : c.texto));
    g->drawFastHLine(cx - larg / 2, y + 11, larg, misturar(luz, c.fundo, 74, 100));
    if (a.hasContext && a.contextPct > 0)
        g->fillRect(cx - larg / 2, y + 10, std::max(2, larg * std::min(a.contextPct, 100) / 100),
                    2, misturar(luz, c.fundo, e == PARADO ? 40 : 0, 100));
    const uint16_t doHolo = misturar(luz, FG, 38, 100);
    drawTempo(g, v.x, y + 17, v.w, tempoDe(a, e),
              e == PARADO ? misturar(c.texto, c.fundo, 52, 100)
              : g_propria == aj::HOLOGRAMA || e == PRONTO ? doHolo : viva(FG), true);
}

// ---- O Pulso ----
// A altura da linha no ponto `x` do trecho: onda em quem roda, disparo em quem espera.
float pulsoEm(const Alvo &v, Estado e, int x) {
    if (g_stale || e == PRONTO || e == PARADO) return 0;
    const float u = (x - v.x) / (float)v.w, calma = sinf((float)M_PI * u);
    if (e == RODA)
        return calma * 4.5f * sinf(x / 7.0f - millis() % 1068 * 2 * (float)M_PI / 1068);
    const float f = fmodf(u * 3 + 1 - millis() % 900 / 900.0f, 1);
    return calma * (f < 0.08f ? -125 * f
                    : f < 0.20f ? -10 + 183 * (f - 0.08f)
                    : f < 0.30f ? 12 - 120 * (f - 0.20f) : 0);
}

// Um trecho da linha, com o halo. `luz` e onde esta o ponto claro que a percorre.
void drawPulso(Arduino_Canvas *g, const Alvo &v, int y0, Estado e, int luz) {
    uint16_t *fb = g->getFramebuffer();
    const uint16_t cor = luzDe(e), fio = misturar(cor, FG, 18, 100);
    if (e == PARADO) {
        for (int x = v.x; x < v.x + v.w; x += 6)
            g->drawFastHLine(x, y0, 3, misturar(cor, tinta().fundo, 48, 100));
        return;
    }
    int antes = y0 + lroundf(pulsoEm(v, e, v.x));
    for (int x = v.x; x < v.x + v.w; x++) {
        const int y = y0 + lroundf(pulsoEm(v, e, x));
        const int de = std::min(y, antes), h = abs(y - antes) + 2;
        antes = y;
        for (int d = 1; d < 7; d++)
            for (int yy : {de - d, de + h - 1 + d}) {
                uint16_t &p = fb[posNoQuadro(x, yy)];
                p = misturar(p, cor, 30 - 4 * d, 100);
            }
        const int perto = luz - x;
        g->drawFastVLine(x, de, h, perto >= 0 && perto < 46
                                       ? misturar(fio, RGB565(255, 252, 244), 100 - 2 * perto, 100)
                                       : fio);
    }
}

// ---- O Holograma ----
// O bicho e desenhado como sempre e depois relido: cada ponto dele vira uma linha de luz na
// cor do estado, mais forte no contorno, e o olho vira vazio.
void drawHolograma(Arduino_Canvas *g, int cx, int chao, int esc, const Agent &a, Estado e,
                   uint16_t fundo) {
    const uint16_t luz = luzDe(e);
    const bool ligado = e != PARADO && !g_stale;
    uint16_t *fb = g->getFramebuffer();
    for (int j = 0; ligado && j < 16 * esc; j++) {       // o cone que sai do emissor
        const float m = 10 * esc + j * 0.35f;
        for (int x = -(int)m; x <= m; x++)
            if ((x + j) % 2 == 0)
                g->drawPixel(cx + x, chao - 3 - j,
                             misturar(fundo, luz, 46 * (1 - j / (16.0f * esc)) *
                                                      (1 - x * x / (m * m)), 100));
    }

    const int w = 36 * esc, h = 25 * esc, x0 = cx - 17 * esc, y0 = chao - 6 - 24 * esc;
    static std::vector<uint16_t> atras, caixa;
    atras.resize(w * h); caixa.resize(w * h);
    const auto em = [&](int i, int j) -> uint16_t & { return fb[posNoQuadro(x0 + i, y0 + j)]; };
    for (int k = 0; k < w * h; k++) atras[k] = em(k % w, k / w);
    // Num fundo de cor impossivel, para saber o que e bicho.
    const uint16_t VAZIO = 0x0821;
    g->fillRect(x0, y0, w, h, VAZIO);
    const bool passo = ligado && millis() / (e == RODA ? 300 : 550) % 2;
    drawBicho(g, cx - 16 * esc, chao - 6 - 22 * esc, esc, a, e, passo);
    for (int k = 0; k < w * h; k++) {
        const uint16_t p = em(k % w, k / w);
        const int clara = ((p >> 11) * 24 + (p >> 5 & 63) * 24 + (p & 31) * 8) / 10;
        caixa[k] = p == VAZIO || clara < 45 || clara > 235 ? 0 : std::max(1, clara);
    }
    const int varre = h - (int)(millis() / 14 % (h + 60));       // a faixa que sobe
    for (int j = 0; j < h; j++) {
        // Esperando, a imagem falha de vez em quando.
        const int falha = e == ESPERA && ligado && millis() / 90 % 11 < 2 && j / esc % 7 < 2
                              ? esc : 0;
        for (int i = 0; i < w; i++) {
            const int de = i - falha, k = j * w + de;
            uint16_t cor = atras[j * w + i];
            if (de >= 0 && caixa[k]) {
                const bool borda = de < esc || de >= w - esc || j < esc || j >= h - esc ||
                                   !caixa[k - esc] || !caixa[k + esc] ||
                                   !caixa[k - esc * w] || !caixa[k + esc * w];
                int b = borda ? 100 : std::min(78, 40 + std::max(0, caixa[k] - 104) * 34 / 84);
                if (j % 2) b = b * 42 / 100;
                b = b * (!ligado ? 34 : e == PRONTO ? 80 : 100) / 100;
                if (ligado && abs(j - varre) < 3) b = std::min(100, b + 30);
                cor = misturar(fundo, luz, b, 100);
                if (borda && ligado && j % 2 == 0) cor = misturar(cor, FG, 34, 100);
            }
            em(i, j) = cor;
        }
    }
    // O emissor no chao.
    const int m = 15 * esc;
    g->drawFastHLine(cx - m, chao - 2, 2 * m, misturar(fundo, luz, ligado ? 60 : 30, 100));
    g->fillRect(cx - m + 4, chao - 1, 2 * m - 8, 2,
                ligado ? misturar(luz, FG, 45, 100) : misturar(fundo, luz, 50, 100));
    if (e == PRONTO && ligado)
        drawPecas(g, cx + 14 * esc, chao - 8 - 22 * esc, 1, VISTO, &luz);
}

// ---- O que o Pulso e o Holograma dividem: o cabecalho, os limites e o rodape ----
void drawLimiteProprio(Arduino_Canvas *g, int cx, int cy, const Metric &m, int janela,
                       const Clock *rel, const char *titulo) {
    const Tinta &c = tinta();
    const bool emPe = display::retrato(), holo = g_propria == aj::HOLOGRAMA;
    const int  R = holo ? (emPe ? 54 : 62) : (emPe ? 52 : 60);
    const uint16_t cor = !m.known || m.memoria ? MUTED : colorOf(m.level);
    const int pct = m.known ? std::max(0, std::min(m.pct, 100)) : 0, ritmo = ritmoPct(m, janela);
    const auto angulo = [](float p) { return (p / 50 - 0.5f) * (float)M_PI; };

    if (holo) {
        // Cinquenta tracos, acesos ate o gasto; o comprido e o ritmo.
        const int N = 50, cheio = (pct * N + 50) / 100, marca = ritmo < 0 ? -1 : ritmo * N / 100;
        for (int j = -R - 1; j <= R + 1; j++)
            for (int i = -R - 1; i <= R + 1; i++) {
                const float d = hypotf(i, j);
                if (d < R - 17 || d > R + 1) continue;
                const float u = fmodf(atan2f(j, i) / (2 * (float)M_PI) + 1.25f, 1) * N;
                const int   k = (int)u % N;
                const float lado = fabsf(u - (int)u - 0.5f) * 2 * (float)M_PI / N * d;
                const auto  corte = [](float f) { return std::max(0.0f, std::min(1.0f, f)); };
                const float f = corte(1.75f - lado) * corte(d - (R - (k == marca ? 16 : 11)) + 0.5f) *
                                corte(R - d + 0.5f);
                if (f < 0.05f) continue;
                g->drawPixel(cx + i, cy + j,
                             misturar(c.fundo, k == marca ? viva(c.texto)
                                               : k == cheio - 1 ? misturar(cor, FG, 50, 100)
                                               : k < cheio ? cor : c.trilho, f * 100, 100));
            }
    } else {
        g->fillArc(cx, cy, R, R - 3, 0, 360, c.trilho);
        if (pct) g->fillArc(cx, cy, R, R - 3, 270, 270 + pct * 3.6f, cor);
        // A ponta acesa do gasto, e um ponto por dentro onde o ritmo estaria.
        const int px = cx + lroundf((R - 1.5f) * cosf(angulo(pct)));
        const int py = cy + lroundf((R - 1.5f) * sinf(angulo(pct)));
        for (int d = 6; d > 2; d--) g->drawCircle(px, py, d, misturar(c.fundo, cor, 44 - 6 * d, 100));
        g->fillCircle(px, py, 3, misturar(cor, FG, 70, 100));
        if (ritmo >= 0)
            g->fillRect(cx + lroundf((R - 8) * cosf(angulo(ritmo))) - 1,
                        cy + lroundf((R - 8) * sinf(angulo(ritmo))) - 1, 3, 3, c.fraca);
    }

    const std::string t = pctText(m);
    int corpo = holo ? (emPe ? 3 : 4) : (emPe ? 4 : 5);
    if (t.size() > 3) corpo--;
    centrar(g, cx, cy - 4 - corpo * 7 / 2, t, cor, corpo);
    centrar(g, cx, cy + (emPe ? 16 : 23), titulo, c.fraca, 1);

    const std::string prazo = m.known && !m.resets.empty() ? m.resets : "-";
    const std::string inst  = instanteCurto(g, m, rel, 76);
    const uint16_t    forte = m.known && !m.memoria ? viva(c.texto) : MUTED;
    escreverDeja(g, emPe ? cx : -(cx + R + 12), emPe ? cy + R + 24 : cy - 3, prazo, forte);
    escreverDeja(g, emPe ? cx : -(cx + R + 12), emPe ? cy + R + 42 : cy + 17, inst, c.fraca);
}

void montarInstrumento(Arduino_Canvas *g, const Status &s, int staleSeconds) {
    const Tinta &c = tinta();
    const bool emPe = display::retrato(), holo = g_propria == aj::HOLOGRAMA;
    const int  W = display::telaW();
    g->fillScreen(c.fundo);
    if (s.clock.known) {
        g->setTextSize(HORA_SZ);
        escrever(g, W - R_MARG - larguraHora(s.clock), emPe ? 10 : 6, s.clock.hm, viva(c.texto));
        g->setTextSize(1);
        const std::string dia = s.clock.weekday + " " + s.clock.date.substr(0, 2);
        if (!emPe)
            escrever(g, W - R_MARG - larguraHora(s.clock) - 12 - (int)dia.size() * 6, 20, dia, c.fraca);
    }
    if (s.viaSlave) drawSeloVia(g, W - R_MARG - larguraSeloVia(s.tag), 44, s.tag);

    const int cy = emPe ? 116 : 112;
    drawLimiteProprio(g, emPe ? 86 : 84, cy, s.session, JANELA_5H, &s.clock, "SESSAO");
    drawLimiteProprio(g, emPe ? 234 : 310, cy, s.week, JANELA_7D, &s.clock, "SEMANA");

    if (s.fableKnown) {
        const uint16_t cor = s.fableMemoria ? MUTED : colorOf(s.fableLevel);
        const int y = emPe ? 229 : 190, larg = holo ? 160 : emPe ? 150 : 220, x = (W - larg) / 2;
        const int ate = larg * std::max(0, std::min(s.fablePct, 100)) / 100;
        for (int i = 0; holo && i < larg; i += 4)
            g->fillRect(x + i, y - 2, 2, 5, i < ate ? cor : c.trilho);
        if (!holo) {
            g->drawFastHLine(x, y, larg, c.trilho);
            g->fillRect(x, y - 1, ate, 2, cor);
        }
        escrever(g, x - 38, y - 3, "FABLE", c.fraca);
        escrever(g, x + larg + 8, y - 3, std::to_string(s.fablePct) + "%", cor);
    }

    const int n = ui::paginas(), y = emPe ? 468 : 311;
    for (int i = 0; i < n; i++) {
        const int x = W / 2 + i * 14 - (n - 1) * 7;
        if (i) g->fillRect(x - 1, y - 1, 3, 3, misturar(c.fraca, c.fundo, 42, 100));
        else   g->fillCircle(x, y, 3, viva(c.texto));
    }
    const std::string aviso = avisoProprio(s, staleSeconds);
    escrever(g, W - R_MARG - (int)aviso.size() * 6, y - 4, aviso, C_YELL);
}

void animarInstrumento(Arduino_Canvas *g, const Status &s) {
    const Tinta &c = tinta();
    const bool emPe = display::retrato(), holo = g_propria == aj::HOLOGRAMA;
    const int  W = display::telaW(), yNome = emPe ? 18 : 14;
    tirarEnfeites(g);
    g->fillRect(R_MARG, yNome, NOME_LEN * 12 + 10, 16, c.fundo);
    const uint16_t cNome = holo ? viva(c.texto) : LARANJA;
    g->setTextSize(2);
    escrever(g, R_MARG, yNome, std::string(NOME_PAINEL, g_nomeLetras), cNome);
    g->setTextSize(1);
    if (g_nomeCursor) g->fillRect(R_MARG + 1 + g_nomeLetras * 12, yNome, 7, 14, cNome);

    // No Holograma, um arco fino da a volta por fora de cada medidor.
    uint16_t *fb = g->getFramebuffer();
    for (int k = 0; holo && !g_stale && k < 240; k++) {
        const int   qual = k / 120, r = emPe ? 59 : 67;
        const float a = (millis() % 9000 / 9000.0f * 2 * (float)M_PI + k % 120 * 1.1f / 120) *
                        (qual ? -1 : 1);
        enfeitar(fb, lroundf((emPe ? qual ? 234 : 86 : qual ? 310 : 84) + r * cosf(a)),
                 lroundf((emPe ? 116 : 112) + r * sinf(a)),
                 misturar(c.fundo, c.texto, k % 120 * 3 / 4, 100), c.fundo);
    }

    const Lugares l(s);
    if (l.onde.empty()) return;
    const int topo = l.onde[0].y - 1, filas = l.onde.back().y > l.onde[0].y ? 2 : 1;
    g->fillRect(0, topo, W, l.onde.back().y + l.onde.back().h - topo, c.fundo);
    const int corre = millis() % 4200 * ((W + 60) * filas) / 4200;
    for (size_t i = 0; i < l.onde.size(); i++) {
        const Alvo &v = l.onde[i];
        const int cx = v.x + v.w / 2, esc = v.w >= 70 ? 2 : 1, chao = v.y + (holo ? 54 : 50);
        if (i >= l.quem.size()) {
            centrar(g, cx, chao - 16, "+" + std::to_string(l.sobra), viva(c.texto), 2);
            centrar(g, cx, chao + 14, "agentes", c.fraca, 1);
            continue;
        }
        const Agent &a = s.agents[l.quem[i]];
        const Estado e = estadoDe(a);
        if (holo) {
            drawHolograma(g, cx, chao, esc, a, e, c.fundo);
        } else {
            const bool passo = !g_stale && millis() / (e == RODA ? 300 : 550) % 2;
            drawPulso(g, v, chao, e, g_stale ? -1 : R_MARG + corre - (v.y > l.onde[0].y) * (W + 60));
            drawBicho(g, cx - 16 * esc, chao - 22 * esc + lroundf(pulsoEm(v, e, cx) * 0.8f), esc,
                      a, e, passo);
        }
        drawRotulo(g, v, chao + (holo ? 10 : 14), a, e);
    }
}

// ---- A Matriz LED ----
// Uma grade de LEDs de 3x3 a cada 4 px. `fixos` e o que o desenho completo acendeu, `leds`
// o quadro de agora e `naTela` o que ja foi pintado: so o LED que mudou custa.
struct Matriz {
    std::vector<uint16_t> fixos, leds, naTela;
    int w = 0, h = 0;
} g_led;
const uint16_t LED_OFF    = RGB565(24, 24, 32);
const uint16_t SEM_LED    = 0x0001;      // debaixo de um rotulo a placa e lisa

void acender(int x, int y, uint16_t cor) {
    if (x < 0 || x >= g_led.w || y < 0 || y >= g_led.h) return;
    uint16_t &p = g_led.leds[y * g_led.w + x];
    if (p != SEM_LED) p = cor;
}

void pintarLed(Arduino_Canvas *g, int px, int py, uint16_t cor) {
    const uint16_t fundo = TINTAS[aj::MATRIZ - aj::PULSO].fundo;
    if (cor == SEM_LED) { g->fillRect(px, py, 3, 3, fundo); return; }
    const uint16_t canto = misturar(cor, fundo, 38, 100);
    g->fillRect(px, py, 3, 3, canto);
    g->drawFastHLine(px, py + 1, 3, cor);
    g->drawFastVLine(px + 1, py, 3, cor);
}

// As letras de 5x7 da fonte da placa que aparecem em LED, uma coluna por byte.
void ledTexto(int x, int y, const std::string &t, uint16_t cor) {
    static const char LETRAS[] = "0123456789%-CLAUDINHO";
    static const uint8_t COLUNAS[][5] = {
        {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00},
        {0x72, 0x49, 0x49, 0x49, 0x46}, {0x21, 0x41, 0x49, 0x4D, 0x33},
        {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
        {0x3C, 0x4A, 0x49, 0x49, 0x31}, {0x41, 0x21, 0x11, 0x09, 0x07},
        {0x36, 0x49, 0x49, 0x49, 0x36}, {0x46, 0x49, 0x49, 0x29, 0x1E},
        {0x23, 0x13, 0x08, 0x64, 0x62}, {0x08, 0x08, 0x08, 0x08, 0x08},
        {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x40, 0x40, 0x40, 0x40},
        {0x7C, 0x12, 0x11, 0x12, 0x7C}, {0x3F, 0x40, 0x40, 0x40, 0x3F},
        {0x7F, 0x41, 0x41, 0x41, 0x3E}, {0x00, 0x41, 0x7F, 0x41, 0x00},
        {0x7F, 0x04, 0x08, 0x10, 0x7F}, {0x7F, 0x08, 0x08, 0x08, 0x7F},
        {0x3E, 0x41, 0x41, 0x41, 0x3E}};
    for (char c : t) {
        const char *p = strchr(LETRAS, c);
        for (int k = 0; p && *p && k < 35; k++)
            if (COLUNAS[p - LETRAS][k / 7] >> k % 7 & 1) acender(x + k / 7, y + k % 7, cor);
        x += 6;
    }
}

// O nome em pe, em 3x5: e o que cabe ao lado da hora.
void ledNome(int x, int y, int letras, uint16_t cor) {
    static const uint16_t L[] = {074447, 044447, 025755, 055557, 065556,
                                 072227, 065555, 055755, 075557};
    for (int n = 0; n < letras; n++)
        for (int k = 0; k < 15; k++)
            if (L[n] >> (14 - k) & 1) acender(x + 4 * n + k % 3, y + k / 3, cor);
}

// Os prazos e os tempos, em algarismos de 3x7; o 'm' tem 5 de largura.
int ledLargura(const std::string &t) {
    return (int)t.size() * 4 - 1 + 2 * (t.find('m') != std::string::npos);
}
void ledNumero(int cx, int y, const std::string &t, uint16_t cor) {
    // Um digito octal por linha, de cima para baixo.
    static const char     SINAIS[] = "0123456789hds-+";
    static const uint32_t LINHAS[] = {07555557, 02622227, 07117447, 07117117, 05557111,
                                      07447117, 07447557, 07112222, 07557557, 07557117,
                                      04447555, 01117557, 00074717, 00007000, 00027200};
    static const uint8_t  EME[] = {0, 0, 0, 26, 21, 21, 21};
    int x = cx - ledLargura(t) / 2;
    for (char c : t) {
        const int   w = c == 'm' ? 5 : 3;
        const char *p = strchr(SINAIS, c);
        for (int j = 0; j < 7; j++) {
            const int linha = c == 'm' ? EME[j] : p && *p ? LINHAS[p - SINAIS] >> 3 * (6 - j) & 7 : 0;
            for (int i = 0; i < w; i++)
                if (linha >> (w - 1 - i) & 1) acender(x + i, y + j, cor);
        }
        x += w + 1;
    }
}

// O bicho em 16x11 LEDs: '#' aceso, '-' olho. Quem nao tem bicho e um disco.
bool ledDoBicho(const Agent &a, Estado e, bool passo, int i, int j) {
    static const char *CLAUDE_LED[] = {
        "..############..", "..############..", "..##-######-##..", "..##-######-##..",
        "################", "################", "..############..", "..############..",
        "...#.#....#.#...", "...#.#....#.#...", "...#.#....#.#..."};
    static const char *PI_LED[] = {
        ".##############.", "################", "####-######-####", "####-######-####",
        ".##############.", "....##....##....", "....##....##....", "....##....##....",
        "....##....##....", "....##....##....", "....##....###..."};
    static const char *DORME_LED[] = {
        "...##########...", "..############..", ".##############.", ".##--######--##.",
        "################", "################", ".##############."};
    const bool pi = a.agent == "pi";
    if (!pi && !ehClaude(a)) return (i - 8) * (i - 8) + (j - 5) * (j - 5) < 18;
    if (e == PARADO) return j >= 4 && DORME_LED[j - 4][i] == '#';
    if (e == ESPERA && !pi && i > 13) return j >= !passo && j < 5;       // o braco no ar
    if (e == RODA && j == 10 && (pi ? (i < 8) == passo : (i == 3 || i == 10) == passo)) return false;
    const char c = (pi ? PI_LED : CLAUDE_LED)[j][i];
    return c == '#' || (c == '-' && e == PRONTO && j == 2);
}

struct Impresso { int cx, y; std::string t; uint16_t cor; bool negrito; };

// O nome, a hora e os agentes, por cima dos fixos; e uma coluna mais clara correndo a grade.
void animarMatriz(Arduino_Canvas *g, const Status &s) {
    const Tinta &c = tinta();
    const bool emPe = display::retrato();
    g_led.leds = g_led.fixos;
    if (emPe) ledNome(4, 5, g_nomeLetras, LARANJA);
    else      ledTexto(4, 2, std::string(NOME_PAINEL, g_nomeLetras), LARANJA);
    for (int y : {emPe ? 6 : 4, emPe ? 9 : 7})
        if (s.clock.known && millis() / 500 % 2) acender(g_led.w - 20, y, viva(FG));

    const Lugares l(s);
    for (size_t i = 0; i < l.onde.size(); i++) {
        const Alvo &v = l.onde[i];
        const int cx = (v.x + v.w / 2 + 2) / 4, y = (v.y + 2) / 4 + (emPe ? 2 : 0);
        if (i >= l.quem.size()) {
            ledNumero(cx, y + 4, "+" + std::to_string(l.sobra), viva(FG));
            continue;
        }
        const Agent &a = s.agents[l.quem[i]];
        const Estado e = estadoDe(a);
        const bool   passo = !g_stale && millis() / (e == RODA ? 300 : 550) % 2;
        const uint16_t luz = luzDe(e), apagada = misturar(luz, c.fundo, 32, 100);
        const uint16_t cor = e == PARADO ? apagada : e == ESPERA && passo ? misturar(luz, FG, 34, 100) : luz;
        // No lugar estreito ele fica sem os bracos, que encostariam no vizinho.
        const int larg = v.w >= 72 ? 16 : 12, corte = (16 - larg) / 2;
        for (int k = 0; k < 16 * 11; k++)
            if (k % 16 >= corte && k % 16 < 16 - corte && ledDoBicho(a, e, passo, k % 16, k / 16))
                acender(cx - 8 + k % 16, y + k / 16, cor);
        const int ate  = a.hasContext ? (larg * std::min(a.contextPct, 100) + 50) / 100 : 0;
        for (int k = 0; k < larg; k++)
            acender(cx - larg / 2 + k, y + 12, k < ate ? (e == PARADO ? apagada : luz) : c.trilho);
        std::string t = tempoDe(a, e);
        const size_t letra = t.find_first_of("hm");
        if (letra != std::string::npos && ledLargura(t) > v.w / 4 - 4) t.resize(letra + 1);
        ledNumero(cx, y + 18, t, e == PARADO ? apagada : e == PRONTO ? luz : viva(FG));
    }

    const int coluna = millis() / 38 % (g_led.w + 50);
    for (int k = 0; !g_stale && k < g_led.h * 3; k++) {
        const int x = coluna - k % 3, y = k / 3;
        if (x >= 0 && x < g_led.w && g_led.leds[y * g_led.w + x] == LED_OFF)
            acender(x, y, misturar(LED_OFF, RGB565(92, 104, 132), 60 - k % 3 * 18, 100));
    }
    for (int k = 0; k < g_led.w * g_led.h; k++) {
        if (g_led.leds[k] == g_led.naTela[k]) continue;
        g_led.naTela[k] = g_led.leds[k];
        pintarLed(g, k % g_led.w * 4, k / g_led.w * 4, g_led.leds[k]);
    }
}

void montarMatriz(Arduino_Canvas *g, const Status &s, int staleSeconds) {
    const Tinta &c = tinta();
    const bool emPe = display::retrato();
    const int  W = display::telaW(), H = display::telaH();
    g->fillScreen(c.fundo);
    g_led.w = W / 4; g_led.h = H / 4;
    g_led.leds.assign(g_led.w * g_led.h, LED_OFF);
    g_led.naTela.assign(g_led.w * g_led.h, SEM_LED);

    // O que e pequeno e texto impresso, e onde ele esta nao ha LED.
    std::vector<Impresso> textos;
    const auto imprimir = [&](int cx, int y, const std::string &t, uint16_t cor, bool negrito) {
        if (t.empty()) return;
        const int w = (int)t.size() * (negrito ? 7 : 6), x = cx - w / 2;
        textos.push_back({x, y, t, cor, negrito});
        for (int j = y / 4; j < y / 4 + 3; j++)
            for (int i = (x - 3) / 4; i <= (x + w + 1) / 4; i++) acender(i, j, SEM_LED);
    };

    if (s.clock.known && s.clock.hm.size() == 5) {
        ledTexto(g_led.w - 34, emPe ? 4 : 2, s.clock.hm.substr(0, 2), viva(FG));
        ledTexto(g_led.w - 16, emPe ? 4 : 2, s.clock.hm.substr(3), viva(FG));
        if (!emPe)
            imprimir(288, 20, s.clock.weekday + " " + s.clock.date.substr(0, 2), c.fraca, false);
    }
    for (int q = 0; q < 2; q++) {
        const Metric &m = q ? s.week : s.session;
        const int cx = emPe ? (q ? 59 : 20) : (q ? 76 : 18), R = 14, cy = 28;
        const uint16_t cor = !m.known || m.memoria ? MUTED : colorOf(m.level);
        const int ritmo = ritmoPct(m, q ? JANELA_7D : JANELA_5H);
        for (int j = -R; j <= R; j++)
            for (int i = -R; i <= R; i++) {
                const float d = hypotf(i, j);
                if (d > R + 0.3f || d < R - 2.4f) continue;
                const float p = fmodf(atan2f(j, i) / (float)M_PI * 50 + 125, 100);
                acender(cx + i, cy + j, m.known && p < m.pct ? cor
                                        : p < ritmo ? misturar(LED_OFF, cor, 34, 100) : c.trilho);
            }
        const std::string pct = pctText(m);
        ledTexto(cx - ((int)pct.size() * 6 - 1) / 2, cy - 3, pct, cor);
        const std::string prazo = m.known && !m.resets.empty() ? m.resets : "-";
        const std::string inst = instanteCurto(g, m, &s.clock, 60), nome = q ? "SEMANA" : "SESSAO";
        const uint16_t forte = m.known && !m.memoria ? viva(FG) : MUTED;
        if (emPe) {
            imprimir(cx * 4 + 2, (cy + R + 2) * 4, nome, c.fraca, false);
            ledNumero(cx, cy + R + 6, prazo, forte);
        } else {
            const int x = cx + R + 3;
            imprimir(x * 4 + 1 + (int)nome.size() * 3, (cy - 8) * 4, nome, c.fraca, false);
            ledNumero(x + ledLargura(prazo) / 2, cy - 3, prazo, forte);
            imprimir(x * 4 + 1 + (int)inst.size() * 3, (cy + 6) * 4, inst, c.fraca, false);
        }
    }
    if (s.fableKnown) {
        const int y = emPe ? 58 : 47, larg = emPe ? 40 : 60, x = (g_led.w - larg) / 2;
        const uint16_t cor = s.fableMemoria ? MUTED : colorOf(s.fableLevel);
        for (int k = 0; k < larg; k++) acender(x + k, y, k * 100 < s.fablePct * larg ? cor : c.trilho);
        imprimir((x - 5) * 4 - 4, y * 4 - 4, "FABLE", c.fraca, false);
        imprimir((x + larg + 4) * 4, y * 4 - 4, std::to_string(s.fablePct) + "%", cor, false);
    }
    const int n = ui::paginas();
    for (int k = 0; k < n; k++)
        acender((g_led.w - 2 * n + 1) / 2 + 2 * k, g_led.h - 2,
                k ? RGB565(66, 72, 88) : viva(RGB565(255, 196, 92)));
    const std::string aviso = avisoProprio(s, staleSeconds);
    imprimir(W - R_MARG - (int)aviso.size() * 3, H - 12, aviso, C_YELL, false);

    const Lugares l(s);
    for (size_t i = 0; i < l.onde.size(); i++) {
        const Alvo &v = l.onde[i];
        const int y = ((v.y + 2) / 4 + (emPe ? 2 : 0) + 14) * 4;
        if (i >= l.quem.size()) { imprimir(v.x + v.w / 2, y, "AGENTES", c.fraca, false); continue; }
        const Agent &a = s.agents[l.quem[i]];
        std::string nome = a.repo.empty() ? "-" : a.repo.substr(0, (v.w - 6) / 7);
        for (char &k : nome) k = toupper((unsigned char)k);
        imprimir(v.x + v.w / 2, y, nome,
                 viva(a.novo ? LARANJA : deFora(a) ? RGB565(190, 166, 240)
                      : estadoDe(a) == PARADO ? RGB565(140, 148, 166) : FG), true);
    }
    g_led.fixos = g_led.leds;
    animarMatriz(g, s);
    for (const Impresso &o : textos)
        if (o.negrito) escreverNegrito(g, o.cx, o.y + 2, o.t, o.cor);
        else           escrever(g, o.cx, o.y + 2, o.t, o.cor);
}

void animarPropria(Arduino_Canvas *g, const Status &s) {
    g->setTextSize(1);
    if (g_propria == aj::MATRIZ) animarMatriz(g, s);
    else                         animarInstrumento(g, s);
}

void drawPropria(Arduino_Canvas *g, const Status &s, int tema, int staleSeconds) {
    g_propria = tema;
    g->setTextSize(1);
    if (tema == aj::MATRIZ) { montarMatriz(g, s, staleSeconds); return; }
    montarInstrumento(g, s, staleSeconds);
    animarInstrumento(g, s);
}

// A amostra de um deles no menu de temas: o bicho rodando, na caixa `q` ate `chao`.
void drawAmostraPropria(Arduino_Canvas *g, const Alvo &q, int chao, int tema, const Agent &a) {
    g_propria = tema;
    g->fillRoundRect(q.x, q.y, q.w, q.h, 5, tinta().fundo);
    const int cx = q.x + q.w / 2, y = q.y + chao;
    if (tema == aj::PULSO) {
        const Alvo v{q.x + 8, q.y, q.w - 16, q.h};
        drawPulso(g, v, y - 4, RODA, v.x + v.w * 3 / 4);
        drawBicho(g, cx - 32, y - 48, 2, a, RODA, false);
    } else if (tema == aj::HOLOGRAMA) {
        drawHolograma(g, cx, y - 2, 2, a, RODA, tinta().fundo);
    } else {
        for (int k = 0; k < (q.w - 8) / 4 * ((chao - 4) / 4); k++) {
            const int i = k % ((q.w - 8) / 4), j = k / ((q.w - 8) / 4);
            const int bi = i - (q.w - 8) / 8 + 8, bj = j - (chao - 4) / 4 + 13;
            pintarLed(g, q.x + 4 + i * 4, q.y + 4 + j * 4,
                      bi >= 0 && bi < 16 && bj >= 0 && bj < 11 && ledDoBicho(a, RODA, false, bi, bj)
                          ? luzDe(RODA) : LED_OFF);
        }
    }
    g_propria = 0;
}

void drawRetratoNova(Arduino_Canvas *g, const Status &s, int staleSeconds,
                     int opcaoArmada) {
    g->fillScreen(BG);
    if (!s.bloqueio.known) drawCena(g);
    drawHeaderRetrato(g, s, staleSeconds, Canto::Nome);
    drawTurmaRetrato(g, true);
    drawMonte(g, R_MARG, R_HDR_LINHA, R_CARD_W, 2);
    drawMonte(g, R_MARG, R_TOPO_FIM, R_CARD_W, 2);
    drawVaral(g, R_TOPO_FIM + 1, false);

    if (!s.online && s.agents.empty() && !s.doCache) {
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(20, 200);
        g->print("CLAUDIO OFFLINE");
        g->setTextSize(1);
        g->setCursor(20, 226);
        g->print("nenhuma sessao ativa");
    } else if (s.bloqueio.known) {
        drawPerguntaP0(g, s, opcaoArmada);
    } else {
        // As colunas sao as mesmas da tela principal (143 px com vao de 6),
        // entao os atalhos de toque continuam batendo. Cada uma centra o
        // proprio conjunto anel+numeros.
        drawAnelLimite(g, R_MARG, R_LIM_W, s.session, JANELA_5H, &s.clock);
        drawAnelLimite(g, R_MARG + R_LIM_W + R_LIM_GAP, R_LIM_W,
                       s.week, JANELA_7D, &s.clock);
        drawFableRetrato(g, s);
        drawSessoes(g, s);
        drawRodapeRetrato(g, s, 0, staleSeconds);
        drawEnfeites(g, s);
        return;
    }

    drawRodapeRetrato(g, s, 0, staleSeconds);
}

void drawRetrato(Arduino_Canvas *g, const Status &s, int staleSeconds,
                 int opcaoArmada, bool telaToken, const char *telaReset,
                 bool telaOffline) {
    if (telaReset && clawd::resetW()) {
        drawTelaReset(g, s, staleSeconds, telaReset);
        return;
    }
    // Antes da do Token: com o servidor fora, o limite estourado que ela
    // anunciaria e uma leitura velha, e "o outro lado calou" e a resposta a
    // pergunta que quem olha esta fazendo — por que nada muda.
    if (telaOffline && clawd::offlineW()) {
        drawTelaOffline(g, s, staleSeconds);
        return;
    }
    if (telaToken && clawd::tokenW()) {
        drawTelaToken(g, s, staleSeconds);
        return;
    }
    // O Clawd dorme tambem quando o servidor RESPONDE e nao ha sessao nenhuma.
    // E o motivo mais comum dos dois, e ate aqui ele caia no aviso de texto la
    // embaixo — a tela do bicho existia e nunca aparecia no caso que o usuario
    // testa. `offlineW()` porque sem o sprite em cena o texto ainda e o recado.
    if (semSessao(s) && clawd::offlineW()) {
        drawTelaOffline(g, s, staleSeconds);
        return;
    }

    g->fillScreen(BG);
    drawHeaderRetrato(g, s, staleSeconds);
    drawTurmaRetrato(g, false);

    // `!doCache` pela mesma razao da tela deitada: um retrato do cartao nao pode
    // afirmar que nao ha sessao ativa — ele nem guarda a lista. Aqui ele cede o
    // lugar para as duas faixas de limite, que sao exatamente o que o cache
    // trouxe.
    if (!s.online && s.agents.empty() && !s.doCache) {
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(20, 200);
        g->print("CLAUDIO OFFLINE");
        g->setTextSize(1);
        g->setCursor(20, 226);
        g->print("nenhuma sessao ativa");
    } else if (s.bloqueio.known) {
        // Mesma pergunta em tela cheia da pagina deitada, e literalmente a mesma
        // funcao: a geometria dela ja sai de display::telaW/telaH.
        drawPerguntaP0(g, s, opcaoArmada);
    } else {
        drawColunaLimite(g, R_MARG, R_LIM_Y, R_LIM_W, R_LIM_H,
                         "SESSAO", s.session, JANELA_5H);
        drawColunaLimite(g, R_MARG + R_LIM_W + R_LIM_GAP, R_LIM_Y,
                         R_LIM_W, R_LIM_H, "SEMANA", s.week, JANELA_7D,
                         &s.clock);
        drawSessoes(g, s);
    }

    // Pagina 1 agora: a tela nova tomou a bolinha da frente.
    drawRodapeRetrato(g, s, 1, staleSeconds);
}
}  // namespace

namespace ui {

void marcarMotivo(const char *v) { if (v) g_motivo = v; }

void duasFontes(bool v) { g_duasFontes = v; }

void fila(bool v)    { g_fila = v; }
void ajustes(bool v) { g_ajustes = v; g_temas = false; }
void menuDeTemas()   { g_temas = true; }
void tema(int v)     { g_escolha = v; }
void noite(bool v)   { g_noite = v; g_noiteVisto.clear(); }

int paginas() { return display::retrato() ? PAGINAS_EM_PE : PAGINAS_DEITADO; }

bool limiteEstourado(const Status &s) {
    return (s.session.known && s.session.pct >= 100) ||
           (s.week.known && s.week.pct >= 100);
}

// Resolve o ID guardado para uma posicao na lista atual. Se aquele agente
// morreu (ou nunca existiu), cai no primeiro — nunca em indice invalido.
static int indexOfId(const Status &s, const std::string &id) {
    for (size_t i = 0; i < s.agents.size(); i++)
        if (s.agents[i].id == id) return (int)i;
    return 0;
}

// "2026-06-30" -> "30-06-2026". Rearranjo de string e nada mais.
//
// Feito AQUI e nao na API, ao contrario das outras datas do painel: aquelas
// nascem de um carimbo epoch e precisam de fuso, que a placa nao tem. Esta ja
// chega como data pronta, entao virar o dia para a frente e trabalho de
// apresentacao — e o campo continua sendo dado no JSON, nao texto de tela.
//
// Formato inesperado passa direto, sem tentar adivinhar: mostrar a data como a
// API mandou e melhor do que embaralhar pedacos de uma string que nao e o que
// se esperava.
std::string dataDiaPrimeiro(const std::string &iso) {
    if (iso.size() != 10 || iso[4] != '-' || iso[7] != '-') return iso;
    return iso.substr(8, 2) + "-" + iso.substr(5, 2) + "-" + iso.substr(0, 4);
}

// A quarta pagina: o nivel do Clawd.
//
// Os tres numeros que a alimentam vem de lugares diferentes de proposito.
// Turnos e custo sao da API, que ja tem o livro-caixa inteiro e sobrevive a
// cartao morto; as horas de convivio sao do cartao, porque so a placa sabe que
// esteve ligada. Ver nivel.h.
void drawPageNivel(Arduino_Canvas *g, const Status &s, const nivel::Estado &e,
                   float xpDoDia) {
    if (!s.vitalicio.known) {
        // API anterior a este recurso. Dizer o que falta e melhor do que
        // mostrar nivel 1, que seria afirmar sobre uma historia nao contada.
        g->setTextColor(MUTED);
        g->setTextSize(2);
        g->setCursor(14, 140);
        g->print("SEM HISTORICO");
        g->setTextSize(1);
        g->setCursor(14, 168);
        g->print("a API nao publica o bloco vitalicio");
        return;
    }

    const float horas = e.contatoS / 3600.0f;
    int n = nivel::calcular(s.vitalicio.turnos, s.vitalicio.costUsd, horas);
    // Nunca envelhece para tras: se a API perder historia, o bicho fica onde
    // chegou. Um nivel que regride seria pior do que um numero otimista.
    if (n < e.nivelMax) n = e.nivelMax;

    const bool emPe = display::retrato();
    const int  W    = display::telaW();

    char buf[48];

    // ---- O numero, no alto, onde o bicho ficava ----
    // Corpo 3 e nao 2: com o sprite fora, "NIVEL 66" e o unico elemento grande
    // da pagina, e no corpo antigo ele boiava no vazio que o bicho deixou.
    snprintf(buf, sizeof(buf), "NIVEL %d", n);
    g->setTextColor(g_stale ? MUTED : LARANJA);
    g->setTextSize(3);
    g->setCursor((W - (int)strlen(buf) * 18) / 2, emPe ? 150 : 96);
    g->print(buf);

    // Uma linha so, com o periodo e o que falta. Sao as duas coisas que dao
    // contexto ao numero de cima — desde quando conta, e quanto ainda falta —
    // e uma linha basta: ela e legenda do titulo, e nao um bloco de texto.
    {
        char per[24] = "";
        char fal[32] = "";
        if (!s.vitalicio.desde.empty())
            snprintf(per, sizeof(per), "desde %s",
                     dataDiaPrimeiro(s.vitalicio.desde).c_str());
        if (n < 99)   // no 99 nao ha proximo, e "faltam 0 XP" seria ruido
            snprintf(fal, sizeof(fal), "faltam %d XP para o %d",
                     (int)(nivel::xpDoNivel(n + 1) -
                           nivel::xp(s.vitalicio.turnos, s.vitalicio.costUsd,
                                     horas)),
                     n + 1);
        if (per[0] || fal[0]) {
            snprintf(buf, sizeof(buf), "%s%s%s",
                     per, (per[0] && fal[0]) ? "  -  " : "", fal);
            g->setTextColor(MUTED);
            g->setTextSize(1);
            g->setCursor((W - (int)strlen(buf) * 6) / 2, emPe ? 192 : 138);
            g->print(buf);
        }
    }

    // ---- As colunas ----
    // As colunas sobem: sem o bicho, o terco do meio da pagina esta livre.
    const int TOPO = emPe ? 240 : 180;

    snprintf(buf, sizeof(buf), "%ld", s.vitalicio.turnos);
    rotuloValor(g, 14, TOPO, "TURNOS", buf, 2, false);

    snprintf(buf, sizeof(buf), "%.0fh", horas);
    rotuloValor(g, 14, TOPO + 42, "CONVIVIO", buf, 1, false);

    snprintf(buf, sizeof(buf), "%.0f", s.vitalicio.costUsd);
    rotuloValor(g, W - 14, TOPO, "US$", buf, 2, true);

    const float xpAgora = nivel::xp(s.vitalicio.turnos, s.vitalicio.costUsd, horas);

    // O XP DE HOJE, e nao o total. O total ja esta dito de duas formas nesta
    // tela — pelo proprio nivel e pela barra de progresso —, enquanto o ganho do
    // dia e o unico numero daqui que muda enquanto se olha.
    //
    // Com "+" na frente para deixar claro que e ganho, e nao acumulado. Zerado
    // no comeco do dia (ou antes da primeira marca) mostra "+0", que e uma
    // resposta legitima: hoje ainda nao rendeu nada.
    snprintf(buf, sizeof(buf), "+%d", (int)xpDoDia);
    rotuloValor(g, W - 14, TOPO + 42, "XP HOJE", buf, 1, true);

    // ---- A barra de XP no rodape, que nesta pagina esta livre ----
    // O trio de bichos nao e desenhado aqui (ver drawFooter), entao ela tem a
    // largura toda em vez de disputar espaco com eles.
    //
    // Em y=278 de proposito: a fileira do rodape comeca em 289 (as bolinhas de
    // pagina tem centro em SCREEN_H-26 e raio 5, e a idade do dado imprime em
    // SCREEN_H-30). Descer a barra ate 292, como na primeira versao, a fazia
    // passar POR BAIXO das bolinhas e do aviso de contato.
    const float xpDe  = nivel::xpDoNivel(n);
    const float xpAte = nivel::xpDoNivel(n + 1);
    const int   barW  = W - 28;
    const int   barY  = emPe ? 430 : 278;
    float frac = 1.0f;
    if (n < 99 && xpAte > xpDe) {
        frac = (xpAgora - xpDe) / (xpAte - xpDe);
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;
    }
    const int barH = emPe ? 8 : 6;
    g->fillRect(14, barY, barW, barH, TRACK);
    g->fillRect(14, barY, (int)(barW * frac), barH, g_stale ? MUTED : LARANJA);
}

// ---- As paginas deitadas do fim: Semanas (5) e Hoje (6) ----
// As duas moram entre o cabecalho (divisoria em y=42) e a turma do rodape, que
// comeca em ~270. A geometria e a das maquetes aprovadas, que imitam as
// primitivas do Arduino_GFX com as fontes reais: os numeros valem na placa.

// API sem o bloco que a pagina desenha: dizer o que falta, como drawPageNivel,
// e nao pintar zeros que afirmariam um dia parado.
void drawSemHistorico(Arduino_Canvas *g, const char *falta) {
    g->setTextColor(MUTED);
    g->setTextSize(2);
    g->setCursor(14, 140);
    g->print("SEM HISTORICO");
    g->setTextSize(1);
    g->setCursor(14, 168);
    g->print(falta);
}

// Rotulo em corpo 1, valor logo abaixo e, se houver, uma linha de apoio.
// `rotuloValor` faz os dois primeiros, mas so na cor do texto — e aqui as
// LINHAS saem em verde e a SEMANA PASSADA em cinza.
void numeroComRotulo(Arduino_Canvas *g, int x, int y, const char *rotulo,
                     const char *valor, uint16_t cor, int tam,
                     const char *apoio = nullptr) {
    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(x, y);
    g->print(rotulo);
    g->setTextSize(tam);
    g->setTextColor(cor);
    g->setCursor(x, y + 12);
    g->print(valor);
    g->setTextSize(1);
    if (apoio && apoio[0]) {
        g->setTextColor(MUTED);
        g->setCursor(x, y + 12 + 8 * tam + 4);
        g->print(apoio);
    }
}

// O calendario: 5 linhas x 7 colunas, domingo primeiro. A conta de qual dia
// cai em qual celula mora em lib/metrics/semanas.h.
const int SEM_GX = 14, SEM_GY = 78, SEM_CW = 34, SEM_CH = 30, SEM_GAP = 4;
const int SEM_RX = 290;          // a coluna dos numeros da semana

// A quinta pagina deitada: as ultimas cinco semanas, dia a dia.
//
// O DIA DE HOJE vem do relogio da PLACA, o mesmo do cabecalho: e ele que diz
// em que coluna hoje cai. A API manda so os custos, do mais antigo para o mais
// novo, e o ultimo e hoje.
void drawPageSemanas(Arduino_Canvas *g, const Status &s) {
    const Historico &h = s.historico;
    const long agora = hora::agoraLocal();
    const int dow = diaDaSemana(agora);
    if (!h.known) {
        drawSemHistorico(g, "a API nao publica os dias");
        return;
    }
    if (dow < 0) {
        drawSemHistorico(g, "a placa ainda nao sabe que dia e");
        return;
    }

    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(14, 52);
    g->print("5 SEMANAS  (US$ por dia)");
    const char *LETRAS = "DSTQQSS";
    for (int i = 0; i < 7; i++) {
        g->setCursor(SEM_GX + i * (SEM_CW + SEM_GAP) + (SEM_CW - 6) / 2, 66);
        g->write(LETRAS[i]);
    }

    // A escala e o dia mais caro das 35, e nao so dos que aparecem: o dia
    // mais caro nao sai da conta so porque caiu antes do primeiro domingo.
    const int maximo = maiorDia(h);
    const uint16_t quente = g_stale ? MUTED : LARANJA;
    for (int c = 0; c < 35; c++) {
        const int x = SEM_GX + (c % 7) * (SEM_CW + SEM_GAP);
        const int y = SEM_GY + (c / 7) * (SEM_CH + SEM_GAP);
        const int atras = atrasDaCelula(c, dow);
        if (atras < 0) {
            // O resto da semana: so o contorno, para a linha continuar sendo
            // uma semana inteira.
            g->drawRoundRect(x, y, SEM_CW, SEM_CH, 4, TRACK);
            continue;
        }
        const int v = h.dias[HISTORICO_DIAS - 1 - atras];
        g->fillRoundRect(x, y, SEM_CW, SEM_CH, 4,
                         misturar(SUBCARD, quente, calorDoDia(v, maximo), 100));
        // Numero escuro na celula quente e cinza na fria: o contraste que se
        // le nas duas pontas da escala.
        g->setTextColor(v * 100 > maximo * 55 ? BG : MUTED);
        g->setCursor(x + 3, y + 3);
        g->print(diaDoMes(agora, atras));
        if (atras == 0)
            g->drawRoundRect(x - 1, y - 1, SEM_CW + 2, SEM_CH + 2, 5, fgColor());
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "US$ %d", somaDaSemana(h, dow, 0));
    numeroComRotulo(g, SEM_RX, 66, "ESTA SEMANA (DOM-HOJE)", buf, fgColor(), 2);
    snprintf(buf, sizeof(buf), "US$ %d", somaDaSemana(h, dow, 1));
    numeroComRotulo(g, SEM_RX, 104, "SEMANA PASSADA", buf, MUTED, 2);

    if (h.recordeData.empty()) snprintf(buf, sizeof(buf), "-");
    else snprintf(buf, sizeof(buf), "%s  US$ %d", h.recordeData.c_str(),
                  h.recordeUsd);
    numeroComRotulo(g, SEM_RX, 142, "RECORDE", buf, fgColor(), 1);

    if (h.seguidos < 0) snprintf(buf, sizeof(buf), "-");
    else snprintf(buf, sizeof(buf), "%d", h.seguidos);
    numeroComRotulo(g, SEM_RX, 166, "DIAS SEGUIDOS", buf,
                    colorOf(Level::Green), 2);

    // O RESET e o do limite semanal, o mesmo do anel da tela inicial: o dia e
    // a hora da virada e, entre parenteses, quanto falta.
    std::string reset;
    if (s.week.known) {
        const std::string inst = instanteCurto(g, s.week, &s.clock, 176);
        reset = inst.empty() ? s.week.resets
              : s.week.resets.empty() ? inst
              : inst + "  (" + s.week.resets + ")";
    }
    numeroComRotulo(g, SEM_RX, 204, "RESET DA SEMANA",
                    reset.empty() ? "-" : reset.c_str(),
                    g_stale ? MUTED : C_YELL, 1);
}

// O grafico de minutos por hora: uma barra por hora do dia sobre um trilho
// fraco, que e o que faz as horas vazias continuarem sendo horas.
const int HOJE_X0 = 26, HOJE_BASE = 196, HOJE_HMAX = 84, HOJE_PASSO = 18;

// As cores da barra POR MODELO, na ordem da API (maior custo primeiro). O
// laranja da marca vai para o modelo que mais custou; o segundo e o mesmo
// laranja escurecido, para os dois Opus lerem como familia.
uint16_t corDoModelo(int i) {
    // Dado velho: quatro cinzas em degrau, para as fatias continuarem
    // distinguiveis sem nenhuma cor viva.
    if (g_stale) return misturar(MUTED, BG, i * 20, 100);
    switch (i) {
        case 0:  return LARANJA;
        case 1:  return misturar(LARANJA, BG, 45, 100);
        case 2:  return ROXO_PC2;
        default: return H_DONE;
    }
}

// A sexta pagina deitada: o dia de hoje. Quatro numeros, o dia hora a hora e
// de quem foi o custo.
void drawPageHoje(Arduino_Canvas *g, const Status &s) {
    const Works &w = s.works;
    if (!w.known) {
        drawSemHistorico(g, "a API nao publica o bloco works");
        return;
    }

    // ---- Os quatro numeros ----
    char val[24], apoio[32];
    snprintf(val, sizeof(val), "%d", w.trabalhos);
    apoio[0] = '\0';
    if (w.mediana > 0)
        snprintf(apoio, sizeof(apoio), "mediana %s", formatTurno(w.mediana).c_str());
    numeroComRotulo(g, 14, 52, "TURNOS", val, fgColor(), 2, apoio);

    // A espera por voce so aparece quando houve: um "0s" nao diz nada.
    snprintf(val, sizeof(val), "%s", formatTurno(w.seconds).c_str());
    apoio[0] = '\0';
    if (w.blocked > 0)
        snprintf(apoio, sizeof(apoio), "esperou %s", formatTurno(w.blocked).c_str());
    numeroComRotulo(g, 124, 52, "NO TECLADO", val, fgColor(), 2, apoio);

    // Equivalente em preco de API, e nao o que a assinatura cobrou — dai o
    // plano embaixo, que e o que de fato se paga.
    if (w.hasCost) snprintf(val, sizeof(val), "US$%.0f", w.costUsd);
    else           snprintf(val, sizeof(val), "-");
    apoio[0] = '\0';
    for (const PlanoConta &p : s.planos)
        if (p.agente == "claude") snprintf(apoio, sizeof(apoio), "%s", p.rotulo.c_str());
    numeroComRotulo(g, 244, 52, "CUSTO API", val, fgColor(), 2, apoio);

    apoio[0] = '\0';
    if (w.hasLines) {
        contadorCurto(val, sizeof(val), '+', w.linesAdded);
        contadorCurto(apoio, sizeof(apoio), '-', w.linesRemoved);
    } else {
        snprintf(val, sizeof(val), "-");
    }
    numeroComRotulo(g, 364, 52, "LINHAS", val, colorOf(Level::Green), 2, apoio);

    // ---- Minutos por hora ----
    g->setTextColor(MUTED);
    g->setCursor(14, 102);
    g->print("MINUTOS POR HORA");
    if (!w.hasHoras) {
        // `works` de uma API anterior ao grafico: 24 barras zeradas afirmariam
        // um dia parado.
        g->setCursor(14, 150);
        g->print("a API nao publica as horas");
    } else {
        // A hora de agora sai em branco: e a unica barra que ainda cresce.
        int agora = -1;
        if (s.clock.known) sscanf(s.clock.hm.c_str(), "%d", &agora);
        const int barW = HOJE_PASSO - 4;
        const uint16_t trilho = misturar(BG, TRACK, 40, 100);
        for (int hh = 0; hh < 24; hh++) {
            const int bx = HOJE_X0 + hh * HOJE_PASSO;
            g->fillRect(bx, HOJE_BASE - HOJE_HMAX, barW, HOJE_HMAX, trilho);
            // Serrado em 60 por defesa: a API ja une os intervalos e tem o
            // mesmo teto, mas um valor fora do contrato nao pode furar o trilho.
            const int m = w.horas[hh] > 60 ? 60 : w.horas[hh];
            if (m <= 0) continue;
            int bh = HOJE_HMAX * m / 60;
            if (bh < 2) bh = 2;
            g->fillRoundRect(bx, HOJE_BASE - bh, barW, bh, 2,
                             hh == agora ? fgColor() : (g_stale ? MUTED : LARANJA));
        }
        const int marcas[] = {0, 6, 12, 18, 23};
        for (int hh : marcas) {
            snprintf(val, sizeof(val), "%dh", hh);
            g->setCursor(HOJE_X0 + hh * HOJE_PASSO +
                             (barW - (int)strlen(val) * 6) / 2,
                         HOJE_BASE + 4);
            g->print(val);
        }
    }

    // ---- Por modelo ----
    // Quem escolhe os modelos e faz o percentual e fatiasDosModelos (lib).
    if (!s.uso.known) return;
    const int MAX_MOD = 4;
    const std::vector<FatiaModelo> fat = fatiasDosModelos(s.uso, MAX_MOD);
    const int n = (int)fat.size();
    if (!n) return;
    float custo[MAX_MOD];
    for (int i = 0; i < n; i++) custo[i] = fat[i].custo;

    const int Y = 216, BW = SCREEN_W - 28;
    g->setTextColor(MUTED);
    g->setCursor(14, Y);
    g->print("POR MODELO");
    int larg[MAX_MOD];
    fatiasDaBarra(custo, n, BW, 3, larg);
    int x = 14;
    for (int i = 0; i < n; i++) {
        // 1 px a menos em cada fatia: a fresta de fundo e o que separa duas
        // cores vizinhas parecidas.
        if (larg[i] > 1) g->fillRect(x, Y + 12, larg[i] - 1, 8, corDoModelo(i));
        x += larg[i];
    }

    int lx = 14;
    for (int i = 0; i < n; i++) {
        const int pct = fat[i].pct;
        char leg[40];
        if (pct) snprintf(leg, sizeof(leg), "%s %d%%", fat[i].rotulo.c_str(), pct);
        else     snprintf(leg, sizeof(leg), "%s <1%%", fat[i].rotulo.c_str());
        const int lw = 9 + (int)strlen(leg) * 6;
        if (lx + lw > SCREEN_W - 14) break;     // legenda que nao cabe sai inteira
        g->fillRect(lx, Y + 28, 6, 6, corDoModelo(i));
        g->setTextColor(pct ? fgColor() : MUTED);
        g->setCursor(lx + 9, Y + 27);
        g->print(leg);
        lx += lw + 14;
    }
}

// ====================================================================
//  A TELA NOVA DEITADA (pagina 0 em paisagem)
// ====================================================================
//
// A irma da tela nova em pe, e o que muda entre as duas e o que a orientacao
// permite. SEM A FILEIRA DE BICHOS: deitado a faixa barata do flush e de
// COLUNAS, entao um bicho no meio da tela custaria o quadro inteiro (~64 ms)
// em vez dos ~9 do prefixo — e o espaco deles vira tamanho de anel, que era o
// pedido. O que sobra do topo cabe a folhinha, que em pe nao tinha largura.
const int L_MARG    = 14;
const int L_HDR_H   = 42;
// 70 e o maior raio que cabe, e ele nao serve: cada metade tem 226 px e o
// grupo (anel + vao + texto) mediria 232 — o anel sairia 3 px por fora da
// margem, dos DOIS lados. 70 com texto de 72 fecharia em 222, mas ai o
// instante da semana ("Sab 23h", 58 px) fica sem folga nenhuma. 70/76 fecha
// exatamente em 226, com folga ZERO entre os dois grupos, que na tela lê como
// aneis se tocando.
const int L_ANEL_R1 = 68;                  // diametro 136, contra os 128 de antes
const int L_ANEL_R2 = 52;                  // 16 px de espessura
// O VERTICAL INTEIRO, de cima para baixo, e ele e apertado de proposito:
//
//   0..42     cabecalho (nome, folhinha, hora)
//   50..186   os dois aneis (CY 118, raio 68)
//   193..200  a linha do Fable
//   203..266  as sessoes (ver ruasDosAgentes)
//   267..312  a turma, no canto inferior esquerdo
//
// A turma pisa em SCREEN_H-8 e mede ~45 px de altura no tema South Park, entao
// as sessoes tem que terminar antes de 267.
const int L_ANEL_CY = 118;
const int L_FABLE_Y = 194;
// A coluna de texto ao lado do anel. 76 px comportam o pior prazo real
// ("12h05m", 59 px) e o instante em 24h com o dia ("Sab 23h", 58 px); acima
// disso a cascata do `instanteCurto` corta a hora e sobra o dia.
const int L_TXT_W   = 76;
const int L_ANEL_GAP = 10;

void drawAnelDeitado(Arduino_Canvas *g, int cx, int txtX, const char *titulo,
                     const Metric &m, int janelaSeg, const Clock *rel) {
    g->fillArc(cx, L_ANEL_CY, L_ANEL_R1, L_ANEL_R2, 0, 360, TRACK);

    if (m.known) {
        const uint16_t cor = colorOf(m.level);
        const int rp = ritmoPct(m, janelaSeg);
        const float pct = (float)(m.pct < 0 ? 0 : (m.pct > 100 ? 100 : m.pct));
        auto arco = [&](float de, float ate, uint16_t c) {
            if (ate > de)
                g->fillArc(cx, L_ANEL_CY, L_ANEL_R1, L_ANEL_R2,
                           270.0f + de * 3.6f, 270.0f + ate * 3.6f, c);
        };
        if (rp < 0) {
            arco(0, pct, cor);
        } else if (pct > (float)rp) {
            arco(0, pct, cor);
            g->fillArc(cx, L_ANEL_CY, L_ANEL_R1, L_ANEL_R2,
                       270.0f + rp * 3.6f - 2.0f, 270.0f + rp * 3.6f, TRACK);
        } else {
            arco(0, (float)rp, misturar(TRACK, cor, RITMO_FOLGA, 100));
            arco(0, pct, cor);
        }
    }

    drawIris(g, cx, L_ANEL_CY, L_ANEL_R2);

    // O INSTANTE E ESCOLHIDO ANTES DE A FONTE MUDAR, e a ordem e o conserto:
    // a cascata dele mede com `larguraDejaVu`, que devolve o canvas a fonte
    // EMBUTIDA no fim. Chamada no meio do bloco da DejaVu, ela derrubava a
    // fonte no instante seguinte — e so na SEMANA, que e o unico ramo que
    // chega a medir. Na tela, o "Sab 23h" saia em corpo de grade e 10 px mais
    // baixo que o "12:20h" do anel vizinho, porque na embutida o cursor e o
    // TOPO e na DejaVu e a BASELINE. E o mesmo cuidado que drawAnelLimite ja
    // tomava sem dizer por que.
    const std::string inst = instanteCurto(g, m, rel, L_TXT_W);

    // TUDO CENTRADO NA LINHA DO ANEL, e as alturas sao as UTEIS: a fonte
    // embutida deixa a ultima linha da celula vazia (corpo 4 pinta 28 px, e nao
    // 32) e a DejaVu e posicionada pela baseline, com 11 px de glifo acima
    // dela. Escritas a mao, essas duas diferencas punham o miolo 2 px abaixo do
    // centro e o par lateral 1 acima — pouco em cada item, visivel no conjunto.
    const int PCT_H  = 7 * 4;      // corpo 4: 7 linhas de glifo, 4 px cada
    const int ROT_H  = 7;          // corpo 1
    const int DEJA_H = 11;         // glifo da DejaVu acima da baseline
    const int VAO    = 9;
    const int mioloY = L_ANEL_CY - (PCT_H + VAO + ROT_H) / 2;
    const int latY   = L_ANEL_CY - (DEJA_H + VAO + DEJA_H) / 2 + DEJA_H;

    // O percentual e o ROTULO moram os dois no miolo: deitado o anel tem 98 px
    // de vao interno, e o rotulo ali dentro dispensa a linha que em pe tinha de
    // ficar ao lado. O corpo 4 e o degrau que se le do outro lado da sala, que
    // e a distancia deste painel deitado.
    const std::string pct = pctText(m);
    g->setTextColor(!m.known || m.memoria
                        ? MUTED : (g_stale ? MUTED : colorOf(m.level)));
    g->setTextSize(4);
    g->setCursor(cx - (int)pct.size() * 12, mioloY);
    g->print(pct.c_str());
    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(cx - (int)strlen(titulo) * 3, mioloY + PCT_H + VAO);
    g->print(titulo);

    // Prazo e instante ao lado, empilhados e centrados na altura do anel. As
    // duas linhas nascem na MESMA altura nos dois aneis (L_ANEL_CY e comum),
    // entao "3h15m" e "1d13h" ficam na mesma linha da tela, e os instantes
    // logo abaixo — ler os dois limites vira uma comparacao horizontal.
    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(m.known && !m.memoria ? fgColor() : MUTED);
    g->setCursor(txtX, latY);
    g->print(m.known && !m.resets.empty() ? m.resets.c_str() : "-");

    if (!inst.empty()) {
        g->setTextColor(MUTED);
        g->setCursor(txtX, latY + VAO + DEJA_H);
        g->print(inst.c_str());
    }
    g->setFont();
    drawCapaDoAnel(g, cx, L_ANEL_CY, L_ANEL_R1, L_ANEL_R2);
}

// A FOLHINHA: o dia da semana numa faixa laranja e o dia do mes grande
// embaixo, no lugar onde morava a temperatura. O laranja e o do nome, entao o
// topo ganha um segundo ponto da cor da marca. O mes ficou de fora a pedido.
const int FOLHA_W   = 36;
const int FOLHA_H   = 34;
const int FOLHA_GAP = 12;               // da folhinha ate a hora

void drawFolhinha(Arduino_Canvas *g, int x, int y, const Clock &c) {
    if (c.date.size() < 2) return;
    g->fillRoundRect(x, y, FOLHA_W, FOLHA_H, 5, SUBCARD);
    // Faixa com os cantos de cima redondos e a base reta: o retangulo cobre
    // a metade de baixo da faixa arredondada.
    g->fillRoundRect(x, y, FOLHA_W, 12, 5, LARANJA);
    g->fillRect(x, y + 6, FOLHA_W, 6, LARANJA);
    g->setTextSize(1);
    g->setTextColor(BG);
    g->setCursor(x + (FOLHA_W - (int)c.weekday.size() * 6) / 2, y + 2);
    g->print(c.weekday.c_str());
    const std::string dia = c.date.substr(0, 2);    // "22/09" -> "22"
    g->setTextSize(2);
    g->setTextColor(fgColor());
    g->setCursor(x + (FOLHA_W - 24) / 2, y + 15);
    g->print(dia.c_str());
    g->setTextSize(1);
}

// Onde a folhinha comeca: a esquerda da hora, com o vao entre as duas. Quem
// desenha a folhinha e quem mede o nome contam a partir daqui.
int xFolhinha(const Status &s) {
    return SCREEN_W - L_MARG - larguraHora(s.clock) - FOLHA_GAP - FOLHA_W;
}

// Onde o nome do cabecalho deitado deixa de ser dele: o comeco do que vem da
// direita, menos um respiro. Sem relogio conhecido nao ha hora nem folhinha.
// Ninguem chama direto: e o ramo deitado de `limiteDoNome`.
int limiteDoNomeDeitado(const Status &s) {
    return (s.clock.known ? xFolhinha(s) : SCREEN_W - L_MARG) - 8;
}

// O CABECALHO DE TODAS AS TELAS DEITADAS: o nome digitando a esquerda, a
// folhinha e a hora a direita.
//
// Ele nasceu na tela nova e virou o cabecalho de todas a pedido — e a troca
// vale por si: o bicho que morava no canto esquerdo era enfeite ocupando o
// lugar onde a marca deveria estar, e a marca ja tinha que ser escrita ao lado
// dele, gastando duas vezes a mesma largura. Sem ele, o nome comeca na margem
// e sobra espaco para a hora crescer de corpo 3 para 4.
//
// O CANTO CONTINUA SENDO O BOTAO DE GIRAR (ver alvoIconeCabecalho): o alvo
// cobre o nome inteiro, entao o gesto nao mudou de lugar — mudou de desenho.
void drawHeaderDeitado(Arduino_Canvas *g, const Status &s, int staleSeconds) {
    drawNomeCabecalho(g, s);

    if (s.clock.known) {
        g->setTextColor(fgColor());
        g->setTextSize(HORA_SZ);
        g->setCursor(SCREEN_W - L_MARG - larguraHora(s.clock), 6);
        g->print(s.clock.hm.c_str());
        drawFolhinha(g, xFolhinha(s), 4, s.clock);
    }

    // O selo VIA vai ABAIXO da linha, encostado na margem direita: no
    // cabecalho antigo ele disputava a faixa com o titulo e o clima e sumia em
    // silencio quando nao cabia. Aqui ele tem lugar proprio.
    if (s.viaSlave) {
        const int sw = larguraSeloVia(s.tag);
        drawSeloVia(g, SCREEN_W - L_MARG - sw, L_HDR_H + 4, s.tag);
    }

    g->drawFastHLine(L_MARG, L_HDR_H, SCREEN_W - L_MARG * 2,
                     staleSeconds > 0 ? C_YELL : TRACK);
}

// ---- As telas de bicho, DEITADAS ----
// A mesma tela em pe virada nao serve: la o bicho tem 336 px de altura e o
// recado cabe abaixo dele, e aqui a altura util e 250 px. O que sobra deitado e
// LARGURA — 480 px —, entao o bicho fica numa faixa a esquerda e o recado numa
// coluna a direita, na altura dos olhos dele.
//
// A faixa do bicho leva 240 px — metade da largura da tela — e a coluna de
// texto fica com os 194 que sobram. A conta que fecha esse repartir e o recado:
// "CLAUDE" e "OFFLINE" em corpo 3, um por linha, medem 108 e 126 px. Em uma
// linha so a frase pediria 252 e comeria a faixa do bicho inteira; quebrada,
// ela fica MAIOR e ainda sobra faixa.
const int LB_TETO   = L_HDR_H + 8;                 // 50
const int LB_CHAO   = SCREEN_H - 20;               // 300
const int LB_ESQ_W  = 240;
const int LB_TXT_X  = L_MARG + LB_ESQ_W + 18;      // 272

void caixaBichoDeitado(int &larg, int &alt) {
    larg = LB_ESQ_W;
    alt  = LB_CHAO - LB_TETO;
}

void drawTelaBichoDeitado(Arduino_Canvas *g, const Status &s, int staleSeconds,
                          int larg, int alt, int num, int den,
                          bool (*desenhar)(Arduino_Canvas *, int, int, int, int),
                          const char *frase, const char *sub) {
    g->fillScreen(BG);
    drawHeaderDeitado(g, s, staleSeconds);

    // Centrado na faixa nas duas direcoes. Medidos com a escala que
    // `escalaParaCaber` devolve: o Token (224x336) entra em 167x250, limitado
    // pela altura; o Clawd dormindo (192x169) cresce ate 240x211, limitado pela
    // largura. `centerIn` cobre o resto — um sprite maior que a faixa comeca na
    // margem em vez de nascer com x negativo, fora da tela.
    int caixaW, caixaH;
    caixaBichoDeitado(caixaW, caixaH);
    const int folga = (caixaH - alt) / 2;
    desenhar(g, centerIn(L_MARG, LB_ESQ_W, larg),
             LB_TETO + (folga > 0 ? folga : 0), num, den);

    // O bloco de texto e centrado na MESMA faixa do bicho, e por isso a altura
    // dele e somada antes de escrever a primeira linha: sem isso a coluna
    // comeca no topo e o recado fica olhando para a testa do bicho.
    const int H_LINHA = 24 + 4;       // uma linha de corpo 3
    const int H_FRASE = H_LINHA * 2 + 12;
    const int H_SUB   = 11 + 20;      // glifo da DejaVu mais o respiro
    const int H_PRAZO = 38;           // cada par rotulo/valor, o valor em corpo 2
    const int bloco = (frase ? H_FRASE : 0) + (sub ? H_SUB : 0) + H_PRAZO * 2;
    int y = LB_TETO + (caixaH - bloco) / 2;

    if (frase) {
        // Uma palavra por linha, quebrando no espaco. A frase e curta e fixa
        // ("CLAUDE OFFLINE"); o que muda e o corpo, que passou de 2 para 3
        // justamente porque a quebra liberou a largura.
        g->setTextSize(3);
        g->setTextColor(fgColor());
        const char *esp = strchr(frase, ' ');
        if (esp) {
            char primeira[16];
            const size_t n = (size_t)(esp - frase) < sizeof(primeira) - 1
                                 ? (size_t)(esp - frase) : sizeof(primeira) - 1;
            memcpy(primeira, frase, n);
            primeira[n] = '\0';
            g->setCursor(LB_TXT_X, y);
            g->print(primeira);
            g->setCursor(LB_TXT_X, y + H_LINHA);
            g->print(esp + 1);
        } else {
            g->setCursor(LB_TXT_X, y + H_LINHA / 2);
            g->print(frase);
        }
        y += H_FRASE;
    }
    if (sub) {
        g->setFont(&DejaVuSans7pt7b);
        g->setTextSize(1);
        g->setTextColor(MUTED);
        g->setCursor(LB_TXT_X, y + 11);
        g->print(sub);
        g->setFont();
        y += H_SUB;
    }

    // Os dois prazos, um por linha. Eles continuam CERTOS com o servidor fora:
    // nao vem mais do payload, sao contados pela placa a partir do ultimo valor
    // bom (ver lib/metrics/relogio.h).
    //
    // O VALOR em corpo 2 e o rotulo em corpo 1: e o prazo que se le de longe, e
    // o nome da janela so precisa dizer de quem ele e — a mesma divisao de peso
    // dos cartoes de limite.
    //
    // O rotulo e escrito na fonte embutida, que posiciona pelo TOPO, e o valor
    // na DejaVu, que posiciona pela BASELINE. Os dois cursores caem na mesma
    // BASE (y + 22) para que as duas letras se apoiem na mesma linha: o rotulo
    // tem 8 px de altura, entao o topo dele e 22 - 8.
    const char *rotulo[2] = {"SESSAO", "SEMANA"};
    const Metric *m[2]    = {&s.session, &s.week};
    for (int i = 0; i < 2; i++) {
        g->setTextSize(1);
        g->setTextColor(MUTED);
        g->setCursor(LB_TXT_X, y + 14);
        g->print(rotulo[i]);

        g->setFont(&DejaVuSans7pt7b);
        g->setTextSize(2);
        g->setTextColor(fgColor());
        g->setCursor(LB_TXT_X + 6 * 6 + 12, y + 22);
        g->print(m[i]->known && !m[i]->resets.empty() ? m[i]->resets.c_str()
                                                      : "-");
        g->setFont();
        g->setTextSize(1);
        y += H_PRAZO;
    }
}

// A linha do Fable, com largura e altura escolhidas por quem chama: a tela nova
// a centra em 300 px, a fila a estica de margem a margem.
void drawFableDeitado(Arduino_Canvas *g, const Status &s, int x0, int lw, int y) {
    if (!s.fableKnown) return;
    const uint16_t cor = s.fableMemoria ? MUTED : colorOf(s.fableLevel);
    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(x0, y - 1);
    g->print("FABLE");

    char pb[8];
    snprintf(pb, sizeof(pb), "%d%%", s.fablePct);
    const int numX = x0 + lw - 4 * 6;
    g->setTextColor(cor);
    g->setCursor(numX + 4 * 6 - (int)strlen(pb) * 6, y - 1);
    g->print(pb);

    const int bx = x0 + 5 * 6 + 8;
    const int bw = numX - 8 - bx;
    g->fillRoundRect(bx, y + 1, bw, 3, 1, CARD);
    int fill = bw * (s.fablePct < 0 ? 0 : (s.fablePct > 100 ? 100 : s.fablePct)) / 100;
    if (fill > 0 && fill < 3) fill = 3;
    if (fill > 0) g->fillRoundRect(bx, y + 1, fill, 3, 1, cor);
}

void drawDeitadaNova(Arduino_Canvas *g, const Status &s, int staleSeconds,
                     int opcaoArmada) {
    g->fillScreen(BG);
    // Antes do cabecalho: o selo VIA passa na frente do varal.
    if (!s.bloqueio.known) {
        drawCena(g);
        drawVaral(g, L_HDR_H + 1, false);
    }
    drawHeaderDeitado(g, s, staleSeconds);
    drawMonte(g, L_MARG, L_HDR_H, SCREEN_W - L_MARG * 2, 2);
    if (s.clock.known) drawMonte(g, xFolhinha(s) + 2, 5, FOLHA_W - 4, 3);

    if (s.bloqueio.known) {
        drawPerguntaP0(g, s, opcaoArmada);
        drawFooter(g, s, 0, staleSeconds);
        return;
    }

    // ---- Os dois aneis, cada grupo centrado na SUA metade ----
    // Grupo = anel + vao + coluna de texto. Centrar cada um na metade que lhe
    // cabe distribui a linha inteira sem que nenhum encoste na borda — que era
    // o que acontecia com o anel colado na margem e o texto correndo para
    // dentro da metade vizinha.
    const int metade = (SCREEN_W - L_MARG * 2) / 2;
    const int grupo  = L_ANEL_R1 * 2 + L_ANEL_GAP + L_TXT_W;
    const int folga  = (metade - grupo) / 2;
    const int esq    = L_MARG + folga;
    const int dir    = L_MARG + metade + folga;
    drawAnelDeitado(g, esq + L_ANEL_R1, esq + L_ANEL_R1 * 2 + L_ANEL_GAP,
                    "SESSAO", s.session, JANELA_5H, &s.clock);
    drawAnelDeitado(g, dir + L_ANEL_R1, dir + L_ANEL_R1 * 2 + L_ANEL_GAP,
                    "SEMANA", s.week, JANELA_7D, &s.clock);

    // ---- A linha do Fable, centrada ----
    drawFableDeitado(g, s, (SCREEN_W - 300) / 2, 300, L_FABLE_Y);

    drawSessoes(g, s);

    // O rodape e o de toda tela deitada: a turma, as bolinhas e a idade do
    // dado vem dele.
    drawFooter(g, s, 0, staleSeconds);
    drawEnfeites(g, s);
}

// ---- A FILA DE ATENCAO (a primeira tela deitada, arrastada para cima) ----
//
// A mesma tela nova com a pergunta trocada: em vez de "quanto sobrou", QUEM
// PRECISA DE VOCE. Os aneis viram duas barras numa faixa so e o espaco que eles
// soltam vira linhas de sessao de largura inteira, ordenadas por urgencia (ver
// grupos::ordemDaFila). Cabecalho e rodape sao os da tela nova, na mesma
// geometria: `redrawAnimacao` repinta o nome e a turma por prefixo sem saber
// qual das duas esta na tela.
//
// O VERTICAL:
//
//   0..42     cabecalho (nome, folhinha, hora)
//   52..99    os dois limites, lado a lado
//   107..114  a linha do Fable, de margem a margem
//   118..262  ate quatro linhas de sessao (34 px, 3 de vao)
//   267..312  a turma, no canto inferior esquerdo
//
// As linhas terminam em 262 pelo mesmo motivo das sessoes na tela nova: a turma
// comeca em 267, e `redrawAnimacao` limpa a caixa dela sem olhar o que ha em
// cima.
const int FL_LIM_VAO  = 20;
const int FL_LIM_W    = (SCREEN_W - L_MARG * 2 - FL_LIM_VAO) / 2;   // 216
const int FL_ROT_Y    = 52;     // rotulo e previsao, corpo 1
const int FL_PCT_Y    = 64;     // percentual, corpo 3
// A barra comeca depois do pior percentual: "100%" em corpo 3 pinta 69 px.
const int FL_BARRA_DX = 70;
const int FL_BARRA_Y  = 66;
const int FL_BARRA_H  = 8;
const int FL_PRAZO_Y  = 92;     // baseline da DejaVu
const int FL_FABLE_Y  = 108;
const int FL_Y        = FILA_Y0;     // a geometria das linhas mora em lib/layout,
const int FL_ALT      = FILA_ALT;    // junto do hit-test que a le
const int FL_PASSO    = FILA_PASSO;
const int FL_MAX      = FILA_MAX;
const int FL_RAIO     = 7;
// A coluna do nome: depois do estado por extenso ("RODANDO", 42 px) e do turno.
const int FL_NOME_DX  = 70;
const int FL_CTX_W    = 90;     // o trilho do contexto, na ponta direita

// O rotulo e a cor de cada degrau da fila, na ordem de grupos::degrauNaFila.
const char *const FL_ROTULO[] = {"ESPERA", "PRONTO", "RODANDO", "PARADO"};
const uint16_t    FL_COR[]    = {H_BLOCKED, H_DONE, H_WORKING, MUTED};

// Um limite na faixa de cima: rotulo e previsao na primeira linha, o percentual
// grande a esquerda, e a barra com o prazo e o instante embaixo dela. A barra e
// a `drawBar` de sempre — gasto, folga ate o ritmo e fresta —, a mesma
// semantica do anel que ela substitui aqui. `xFim` e onde a previsao termina:
// a margem da metade, ou antes do selo VIA quando ele esta na tela.
void drawLimiteFila(Arduino_Canvas *g, int x, int xFim, const char *titulo,
                    const Metric &m, int janelaSeg, const Clock &rel) {
    g->setTextSize(1);
    g->setTextColor(MUTED);
    g->setCursor(x, FL_ROT_Y);
    g->print(titulo);

    bool perigo = false;
    const std::string prev = textoDaPrevisao(m, janelaSeg, rel, perigo);
    const int pvX = xFim - (int)prev.size() * 6;
    // Sem espaco a previsao some, e nao passa por cima do rotulo.
    if (!prev.empty() && pvX >= x + (int)strlen(titulo) * 6 + 8) {
        g->setTextColor(perigo && !g_stale ? C_RED : MUTED);
        g->setCursor(pvX, FL_ROT_Y);
        g->print(prev.c_str());
    }

    const std::string pct = pctText(m);
    g->setTextColor(!m.known || m.memoria ? MUTED : colorOf(m.level));
    g->setTextSize(3);
    g->setCursor(x, FL_PCT_Y);
    g->print(pct.c_str());
    g->setTextSize(1);

    const int bx = x + FL_BARRA_DX;
    const int bw = x + FL_LIM_W - bx;
    drawBar(g, bx, FL_BARRA_Y, bw, FL_BARRA_H, m, janelaSeg);

    // O prazo e o instante MEDIDOS antes de a fonte mudar: as duas contas
    // devolvem o canvas a fonte embutida (ver drawAnelDeitado).
    const std::string prazo = m.known && !m.resets.empty() ? m.resets : "-";
    const int instX = bx + larguraDejaVu(g, prazo) + 8;
    const std::string inst = instanteCurto(g, m, &rel, x + FL_LIM_W - instX);

    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(m.known && !m.memoria ? fgColor() : MUTED);
    g->setCursor(bx, FL_PRAZO_Y);
    g->print(prazo.c_str());
    if (!inst.empty()) {
        g->setTextColor(MUTED);
        g->setCursor(instX, FL_PRAZO_Y);
        g->print(inst.c_str());
    }
    g->setFont();
}

// Uma linha da fila. Um cartao de fundo SUBCARD com as
// marcas de novo e de turno concluido, faixa de estado na borda, nome, icone da
// CLI, chips de modelo e esforco, contexto com trilho —, esticada na largura
// inteira. O que a largura compra: o ESTADO POR EXTENSO na frente, porque aqui
// ele e a ordem da lista, e o contexto em corpo 2, que se le de longe.
void drawLinhaFila(Arduino_Canvas *g, int y, const Agent &a) {
    const int x = L_MARG;
    const int w = SCREEN_W - L_MARG * 2;
    g->fillRoundRect(x, y, w, FL_ALT, FL_RAIO, SUBCARD);
    drawNovoLinha(g, a.novo, x, y, w, FL_ALT, SUBCARD, FL_RAIO);
    drawAvisoLinha(g, a.done, x, y, w, FL_ALT, SUBCARD, FL_RAIO);
    drawFaixaEstado(g, x, y, 3, FL_ALT, FL_RAIO, corDoEstado(a.state, a.done));

    // O estado e o turno, empilhados. O turno de quem esta PARADO e so quanto
    // durou o ultimo, e sai apagado como no cartao.
    const int d = grupos::degrauNaFila(a);
    g->setTextSize(1);
    g->setTextColor(g_stale ? MUTED : FL_COR[d]);
    g->setCursor(x + 10, y + 6);
    g->print(FL_ROTULO[d]);
    if (a.turnoS >= 0) {
        g->setTextColor(d == 3 ? MUTED : fgColor());
        g->setCursor(x + 10, y + 19);
        g->print(formatTurno(a.turnoS).c_str());
    }

    // O contexto na ponta direita: rotulo, numero em corpo 2 e o trilho. O
    // numero so ganha cor no vermelho (80%+, o nivel da API), que e quando o
    // contexto pede acao; abaixo disso a cor fica com o trilho.
    const int ctxX = x + w - 10 - FL_CTX_W;
    g->setTextColor(MUTED);
    g->setCursor(ctxX, y + 9);
    g->print("CTX");
    char pb[8];
    if (a.hasContext) snprintf(pb, sizeof(pb), "%d%%", a.contextPct);
    else              snprintf(pb, sizeof(pb), "-");
    g->setTextSize(2);
    g->setTextColor(!a.hasContext ? TRACK
                    : a.level == Level::Red ? colorOf(a.level) : fgColor());
    g->setCursor(ctxX + FL_CTX_W - (int)strlen(pb) * 12, y + 5);
    g->print(pb);
    g->setTextSize(1);
    g->fillRoundRect(ctxX, y + FL_ALT - 9, FL_CTX_W, 3, 1, TRACK);
    if (a.hasContext && a.contextPct > 0) {
        int fill = FL_CTX_W * a.contextPct / 100;
        if (fill < 3) fill = 3;
        g->fillRoundRect(ctxX, y + FL_ALT - 9, fill, 3, 1, colorOf(a.level));
    }

    // O nome e os chips param antes do contexto.
    const int nx  = x + FL_NOME_DX;
    const int lim = ctxX - 8;

    // O nome, cortado por medida, na cor da maquina: verde a de casa, violeta a de fora.
    g->setFont(&DejaVuSans7pt7b);
    g->setTextSize(1);
    g->setTextColor(g_stale || tagDe(a.tag).empty() ? fgColor()
                                                    : corDaTag(a.origem));
    std::string nome = a.repo;
    int16_t x1, y1; uint16_t nw, nh;
    while (!nome.empty()) {
        g->getTextBounds(nome.c_str(), 0, 0, &x1, &y1, &nw, &nh);
        if ((int)nw <= lim - nx) break;
        nome.pop_back();
    }
    g->setCursor(nx, y + 15);
    g->print(nome.c_str());
    g->setFont();

    int cx = nx;
    const provedores::Icone ic = provedores::iconeDe(a.agent);
    if (ic.w) {
        drawIconeProvedor(g, cx, y + 18 + (14 - ic.h) / 2, ic,
                          g_stale ? MUTED : provedores::corDe(a.agent), SUBCARD);
        cx += ic.w + 5;
    }
    drawChipsSessao(g, cx, y + 18, a, lim);
}

void drawFilaDeitada(Arduino_Canvas *g, const Status &s, int staleSeconds,
                     int opcaoArmada) {
    // A pergunta em tela cheia vale aqui como na tela nova — e e a tela nova
    // que a desenha, com o mesmo cabecalho e o mesmo rodape.
    if (s.bloqueio.known) {
        drawDeitadaNova(g, s, staleSeconds, opcaoArmada);
        return;
    }

    g->fillScreen(BG);
    drawHeaderDeitado(g, s, staleSeconds);

    // O selo VIA mora abaixo da divisoria, na ponta direita — em cima da
    // previsao da semana. Ela recua para a esquerda dele.
    const int dirSemana = SCREEN_W - L_MARG -
        (s.viaSlave ? larguraSeloVia(s.tag) + 8 : 0);
    const int xSemana = L_MARG + FL_LIM_W + FL_LIM_VAO;
    drawLimiteFila(g, L_MARG, L_MARG + FL_LIM_W, "SESSAO", s.session, JANELA_5H,
                   s.clock);
    drawLimiteFila(g, xSemana, dirSemana, "SEMANA", s.week, JANELA_7D, s.clock);

    drawFableDeitado(g, s, L_MARG, SCREEN_W - L_MARG * 2, FL_FABLE_Y);

    const std::vector<int> ordem = grupos::ordemDaFila(s.agents);
    const int n = (int)ordem.size() < FL_MAX ? (int)ordem.size() : FL_MAX;
    for (int i = 0; i < n; i++)
        drawLinhaFila(g, FL_Y + i * FL_PASSO, s.agents[ordem[i]]);

    if (n == 0) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(L_MARG, FL_Y + 12);
        g->print("nenhuma sessao ativa");
    }

    drawFooter(g, s, 0, staleSeconds);

    // As que nao couberam, abaixo da ultima linha na ponta direita — o canto
    // esquerdo e da turma.
    if ((int)ordem.size() > n) {
        char buf[12];
        snprintf(buf, sizeof(buf), "+%d", (int)ordem.size() - n);
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(SCREEN_W - L_MARG - (int)strlen(buf) * 6,
                     FL_Y + n * FL_PASSO + 1);
        g->print(buf);
    }
}

// O painel de ajustes e a tela da noite moram no fim do arquivo.
void drawAjustes(Arduino_Canvas *g);
bool drawNoite(Arduino_Canvas *g, const Status &s, int staleSeconds);

// Toda saida de drawStatus passa por aqui: o painel de ajustes e desenhado POR
// CIMA do que a pagina acabou de pintar, qualquer que seja ela.
void enviarQuadro(Arduino_Canvas *g) {
    if (g_ajustes) drawAjustes(g);
    display::flush();
}

void drawStatus(const Status &s, int page, const std::string &selectedId,
                int staleSeconds, bool botaoArmado,
                const nivel::Estado &nivelNoCartao, float xpDoDia,
                int opcaoArmada, bool telaToken, const char *telaReset,
                bool telaOffline) {
    g_stale = staleSeconds > 0;
    g_doDia = aj::temaEmCena(aj::AUTO, s.clock);
    const int tema = aj::temaEmCena(g_escolha, s.clock);
    g_tema    = aj::telaPropria(tema) ? aj::NORMAL : tema;
    g_propria = 0;
    // A pergunta, a fila e o aviso de servidor fora continuam na tela de sempre.
    const bool propria = aj::telaPropria(tema) && page == 0 && !s.bloqueio.known &&
                         (display::retrato() || !g_fila) &&
                         (s.online || !s.agents.empty() || s.doCache);
    g_iris.clear();
    g_neva  = false;             // so o fim da tela nova religa
    g_enfeites.clear();
    Arduino_Canvas *g = display::canvas();

    // A NOITE toma o painel inteiro, nas duas orientacoes e em qualquer
    // pagina: a tela apagada nao tem pagina. So envia quando algo que ela
    // mostra mudou — o poll chega a cada 2 s, e a hora so anda de minuto.
    if (g_noite) {
        if (drawNoite(g, s, staleSeconds)) display::flush();
        return;
    }

    // EM PE e outra tela, e nao a mesma tela estreita: cabecalho, ordem
    // vertical e formato dos cards sao proprios. Sai daqui antes de tudo para
    // que nenhuma geometria da paisagem (que e escrita em constantes de
    // SCREEN_W) escape para la.
    if (display::retrato()) {
        // Em pe as paginas sao CINCO: 0 = tela nova, 1 = principal,
        // 2 = contexto, 3 = Clawd, 4 = nivel (ver ui::paginas()).
        if (telaToken || telaReset || telaOffline) {
            // As telas de bicho tomam o painel em qualquer pagina — o caminho
            // da principal ja sabe desenha-las e sai antes de tudo.
            drawRetrato(g, s, staleSeconds, opcaoArmada, telaToken, telaReset,
                        telaOffline);
        } else if (propria) {
            drawPropria(g, s, tema, staleSeconds);
        } else if (page == 0) {
            drawRetratoNova(g, s, staleSeconds, opcaoArmada);
        } else if (page == 1) {
            drawRetrato(g, s, staleSeconds, opcaoArmada, false, nullptr,
                        false);
        } else {
            // A limpeza e incondicional de novo. A quarta pagina pintava a
            // tela inteira com o fundo animado do nivel e pulava o
            // `fillScreen`; esse fundo saiu — era arte por faixa de dezena
            // (20 arquivos), e a particao de flash so cabe o que o painel usa
            // em toda tela. Ver src/assets.h.
            g->fillScreen(BG);
            drawHeaderRetrato(g, s, staleSeconds,
                              page == 3 ? Canto::Clima : Canto::Bicho);
            // Bloqueio em qualquer pagina em pe vira a pergunta em tela
            // cheia: em pe o painel e de relance, e a pergunta e o unico
            // evento que pede acao.
            if (s.bloqueio.known) {
                // A pergunta toma a tela, mas a turma FICA — e ela vai para o
                // topo, no lugar da primeira tela, e nao onde a pagina de
                // contexto a poe: dali para baixo e tudo da pergunta. Sem
                // isto, abrir um bloqueio fora da P0 fazia os quatro sumirem.
                drawTurmaRetrato(g, false);
                drawPerguntaP0(g, s, opcaoArmada);
            } else if (page == 2) {
                // A turma no MESMO lugar da tela inicial, e pela mesma razao:
                // so no topo a faixa barata do flush a alcanca, e so assim ela
                // anima na cadencia dos outros bichos (ver R1_C1_Y).
                drawTurmaRetrato(g, false);
                drawPageContextRetrato(g, s, indexOfId(s, selectedId),
                                       botaoArmado, opcaoArmada);
            } else if (page == 3) {
                drawPageClawd(g, s);
            } else {
                drawPageNivel(g, s, nivelNoCartao, xpDoDia);
            }
            drawRodapeRetrato(g, s, page, staleSeconds);
        }
        enviarQuadro(g);
        return;
    }

    // A limpeza e incondicional de novo. A quarta pagina pintava a tela inteira
    // com o fundo animado do nivel e pulava o `fillScreen` para nao gastar os
    // 15,7 ms medidos escrevendo pixel que o fundo cobria no instante seguinte;
    // esse fundo saiu — era arte por faixa de dezena (20 arquivos), e a
    // particao de flash so cabe o que o painel usa em toda tela. Ver
    // src/assets.h.
    // AS TELAS DE BICHO TAMBEM DEITADAS, e antes de qualquer pagina: elas tomam
    // o painel inteiro, e a ordem entre as duas e a mesma do retrato — com a API
    // muda, o limite estourado que a do Token anunciaria e uma leitura velha.
    //
    // A de RESET nao entra aqui: ela e a unica das tres que continua so em pe
    // (ver telaResetAtiva), e o parametro chega sempre nulo deitado.
    if (telaOffline && clawd::offlineW()) {
        drawTelaOffline(g, s, staleSeconds);
        enviarQuadro(g);
        return;
    }
    if (telaToken && clawd::tokenW()) {
        drawTelaToken(g, s, staleSeconds);
        enviarQuadro(g);
        return;
    }

    // A TELA NOVA DEITADA (e a fila, que mora na mesma pagina) desenha a tela
    // inteira por conta propria — com o MESMO cabecalho e o mesmo rodape das
    // outras paginas —, entao ela sai antes do caminho comum.
    if (page == 0) {
        if (propria)     drawPropria(g, s, tema, staleSeconds);
        else if (g_fila) drawFilaDeitada(g, s, staleSeconds, opcaoArmada);
        else             drawDeitadaNova(g, s, staleSeconds, opcaoArmada);
        enviarQuadro(g);
        return;
    }

    g->fillScreen(BG);
    // O MESMO cabecalho da tela nova em TODAS as paginas deitadas: nome
    // digitando, folhinha e hora. O antigo (mago no canto, titulo ao lado,
    // hora em corpo 3) saiu inteiro — ver drawHeaderDeitado.
    drawHeaderDeitado(g, s, staleSeconds);

    // Tela de OFFLINE so quando nao ha agente NENHUM. Com `online: false` mas
    // agentes na lista, eles estao apenas ociosos (bloqueados) — esconde-los
    // seria repetir o bug que essa marcacao veio corrigir.
    // `!doCache` porque este aviso e uma AFIRMACAO sobre o presente — "nao ha
    // sessao ativa" —, e um retrato restaurado do cartao nao tem como afirmar
    // isso: ele nem guarda lista de agentes. Sem esta guarda, o cache carregava
    // e a tela o escondia, trocando os limites que ele acabou de trazer por uma
    // frase sobre um presente que ninguem observou.
    //
    // E ele so come a PRIMEIRA pagina. As de contexto, do Clawd e do nivel nao
    // dependem de sessao nenhuma, e engoli-las junto era ir alem do que o aviso
    // sabe.
    if (!s.online && s.agents.empty() && !s.doCache && page == 1) {
        g->setTextColor(MUTED);
        g->setTextSize(3);
        g->setCursor(20, 140);
        g->print("CLAUDIO OFFLINE");
        g->setTextSize(1);
        g->setCursor(20, 180);
        g->print("nenhuma sessao ativa");
    } else if (page == 1) {
        drawPageLimits(g, s, opcaoArmada);
    } else if (page == 2) {
        drawPageContext(g, s, indexOfId(s, selectedId), botaoArmado, opcaoArmada);
    } else if (page == 3) {
        drawPageClawd(g, s);
    } else if (page == PAG_SEMANAS) {
        drawPageSemanas(g, s);
    } else if (page == PAG_HOJE) {
        drawPageHoje(g, s);
    } else {
        drawPageNivel(g, s, nivelNoCartao, xpDoDia);
    }

    drawFooter(g, s, page, staleSeconds);
    enviarQuadro(g);
}

bool tickNome(uint32_t nowMs) {
    // O primeiro tick so arma o relogio: sem isto a primeira letra nasceria
    // com atraso zero e o inicio do ciclo dependeria de quando o boot caiu.
    if (!g_nomeMs) { g_nomeMs = nowMs ? nowMs : 1; return false; }

    if (g_nomeLetras < NOME_LEN) {
        if (nowMs - g_nomeMs < NOME_LETRA_MS) return false;
        g_nomeMs = nowMs;
        g_nomeLetras++;
        g_nomeCursor = true;
        g_nomeFase   = 0;
        return true;
    }

    // Nome completo: o cursor pisca por NOME_PISCADAS meias-fases e o ciclo
    // recomeca do zero — e a animacao 1 da prancheta, "escreve e pisca".
    if (nowMs - g_nomeMs < NOME_CURSOR_MS) return false;
    g_nomeMs = nowMs;
    if (++g_nomeFase >= NOME_PISCADAS) {
        g_nomeLetras = 0;
        g_nomeFase   = 0;
        g_nomeCursor = true;
    } else {
        g_nomeCursor = !g_nomeCursor;
    }
    return true;
}

void redrawAnimacao(const Status &s, int staleSeconds,
                    const QuadroAnimacao &q) {
    g_stale = staleSeconds > 0;
    Arduino_Canvas *g = display::canvas();
    if (g_propria) {             // ela se anima inteira, e o que se mexe vai de ponta a ponta
        if (!q.palco) return;
        animarPropria(g, s);
        display::flushPrefix(PANEL_H);
        return;
    }
    // O enfeite e da tela inteira, e com ele o envio e sempre o quadro todo.
    const bool neva = q.palco && g_neva;
    if (q.palco) tirarEnfeites(g);
    std::vector<Fundo> fundos;
    int palcoFim = 0;
    if (q.palco) {
        const Bairro b(s, display::retrato());
        fundos   = b.fundos(s);
        palcoFim = animarAgentes(g, s, b, fundos);
    }
    const auto enviar = [&](int prefixo) {
        if (neva) {
            drawVaral(g, (display::retrato() ? R_TOPO_FIM : L_HDR_H) + 1, true);
            nevar(g, fundos);
        }
        display::flushPrefix(neva ? PANEL_H : prefixo);
    };

    // DEITADO o nome mora no cabecalho e a turma no rodape de toda tela, e sao
    // os mesmos moldes do desenho completo (drawHeaderDeitado, drawFooter). O
    // prefixo e de COLUNAS (ver display::flushPrefix), entao um envio so leva os
    // dois, ate o que acabar mais a direita — e o quadro so do nome para no fim
    // do nome, ~194 colunas contra as ~290 da turma.
    if (!display::retrato()) {
        const int nomeFim  = q.nome  ? drawNomeCabecalho(g, s) : 0;
        const int turmaFim = q.turma ? drawTurmaDeitada(g)     : 0;
        const int cNome    = prefixColumns(0, nomeFim, 4, SCREEN_W);
        const int cTurma   = prefixColumns(0, turmaFim, 6, SCREEN_W);
        enviar(std::max({cNome, cTurma, palcoFim}));
        return;
    }

    // EM PE a faixa barata e o TOPO, e o canto do cabecalho e a turma ja foram
    // postos la de proposito (ver drawRetrato). Entao o prefixo aqui e fixo:
    // vai do topo ate a divisoria da turma, e cobre os dois de uma vez. Sem
    // turma (a tela do Token ou do servidor fora, onde a faixa do topo e da
    // cabeca do bicho), so o canto anima e o envio para na divisoria.
    drawCantoRetrato(g, s, q.nome ? Canto::Nome : Canto::Bicho);
    if (q.turma) drawTurmaRetrato(g, q.nome);
    enviar(std::max(q.turma ? R_TOPO_FIM : R_HDR_LINHA + 2, palcoFim));
}

// Um quadro da danca do bicho da vez, e nada mais.
//
// O irmao do `redrawAnimacao`, pela mesma razao e com a mesma conta. A medida saiu
// da danca antiga do Cartman, de 24 quadros a 70 ms, em que o desenho completo
// nao cabia no intervalo: 15,7 ms de `fillScreen`, o cabecalho e os dois textos
// repintados a toa, e 48 ms de flush de tela inteira. A animacao andava um
// quadro por volta do laco, a ~11 quadros por segundo e com o atraso variando
// conforme o resto da volta — e jitter, na tela, se le como travamento.
//
// Aqui so a caixa do bicho e repintada, e o envio para no pe dele: 347 a 354
// linhas em vez de 480. Os dois textos de baixo nao entram no prefixo porque sao
// ESTATICOS — eles ficam no painel desde o desenho completo da abertura, que e
// quem tem de acontecer antes deste caminho valer.
void redrawReset() {
    const int w = clawd::resetW(), h = clawd::resetH();
    if (!w || !h) return;

    Arduino_Canvas *g = display::canvas();
    const int x = (PANEL_W - w) / 2;

    // O bicho do cabecalho vem JUNTO, e nao pelo `redrawAnimacao`: ele mora dentro
    // do prefixo que este envio ja manda, entao aqui ele custa o decode e mais
    // nada. Pelo outro caminho custaria um envio proprio de 50 linhas.
    drawBichoCabecalho(g);
    // Opaco, e por isso sem limpar a caixa antes: o decode ja entrega o vazio
    // pintado de BG (ver clawd::drawResetOpacoInto).
    clawd::drawResetOpacoInto(g, x, R_RESET_Y, BG);
    display::flushPrefix(R_RESET_Y + h);
}

int agentIndexAt(const Status &s, int x, int y) {
    // Em pe o menu lateral nao existe: a lista mora embaixo, e com a pergunta
    // em tela cheia ela nem foi desenhada.
    if (display::retrato()) {
        if (s.bloqueio.known) return -1;
        const int n = (int)s.agents.size() < R1_LST_MAX ? (int)s.agents.size()
                                                        : R1_LST_MAX;
        const int i = (y - (R1_LST_Y0 - 2)) / R1_LST_PASSO;
        if (y < R1_LST_Y0 - 2 || i >= n) return -1;
        return i;
    }
    if (x < MENU_X) return -1;
    const int i = (y - MENU_Y0) / MENU_ROW;
    if (y < MENU_Y0 || i >= menuVisible((int)s.agents.size())) return -1;
    return i;
}

int cartaoSessaoRetratoAt(const Status &s, int x, int y) {
    if (!display::retrato() || s.bloqueio.known) return -1;
    if (g_propria) {
        const Lugares l(s);
        for (size_t i = 0; i < l.quem.size(); i++)
            if (dentro(l.onde[i], x, y)) return l.quem[i];
        return -1;
    }
    const Bairro b(s, true);
    for (size_t i = 0; i < b.quem.size(); i++)
        if (dentro(b.geo.lotes[i], x, y)) return b.quem[i];
    return -1;
}

// A linha da fila sob o dedo: a mesma geometria (FL_*) e a mesma ordem de
// drawFilaDeitada, e o indice devolvido e o de `s.agents`, e nao o da tela. O
// vao entre duas linhas nao pertence a nenhuma.
int linhaFilaAt(const Status &s, int x, int y) {
    if (display::retrato() || s.bloqueio.known) return -1;
    if (x < L_MARG || x >= SCREEN_W - L_MARG) return -1;
    const std::vector<int> ordem = grupos::ordemDaFila(s.agents);
    const int i = ::linhaFilaAt(y, (int)ordem.size());
    return i < 0 ? -1 : ordem[i];
}

bool cleanButtonAt(const Status &s, const std::string &selectedId, int x, int y) {
    // A area sensivel vale o que o desenho vale. Sem esta pergunta, o retangulo
    // continuaria armando o botao depois de uma compactacao que o fez sumir da
    // tela — um controle invisivel respondendo ao toque.
    if (!botaoVisivel(s, indexOfId(s, selectedId))) return false;
    // Com o bloqueio na tela o botao de limpeza nem foi desenhado. Sem esta
    // guarda o retangulo dele continuaria armado por baixo dos botoes de opcao.
    const int i = indexOfId(s, selectedId);
    if (i >= 0 && i < (int)s.agents.size() && bloqueioDe(s, s.agents[i]))
        return false;
    if (display::retrato()) {
        if (s.bloqueio.known) return false;
        // Alvo com folga vertical: a pilula tem 18 px de altura, e dedo em
        // painel de parede nao acerta 18 px. A folga nao encosta na lista, que
        // comeca 24 px abaixo.
        const int px = PANEL_W - R_MARG - R1_PAD - R1_PIL_TERM - 6 - R1_PIL_LIMPAR;
        return x >= px && x < px + R1_PIL_LIMPAR &&
               y >= R1_PIL_Y - 8 && y < R1_PIL_Y + R1_PIL_H + 8;
    }
    return x >= BTN_X && x < BTN_X + BTN_W && y >= BTN_Y && y < BTN_Y + BTN_H;
}

bool terminalButtonAt(const Status &s, const std::string &selectedId, int x, int y) {
    if (!terminalVisivel(s, indexOfId(s, selectedId))) return false;
    if (display::retrato()) {
        if (s.bloqueio.known) return false;
        const int px = PANEL_W - R_MARG - R1_PAD - R1_PIL_TERM;
        return x >= px && x < px + R1_PIL_TERM &&
               y >= R1_PIL_Y - 8 && y < R1_PIL_Y + R1_PIL_H + 8;
    }
    return x >= BTN_X && x < BTN_X + BTN_W && y >= TB_Y && y < TB_Y + TB_H;
}

std::string paneDoSelecionado(const Status &s, const std::string &selectedId) {
    const int i = indexOfId(s, selectedId);
    if (i < 0 || i >= (int)s.agents.size()) return "";
    return s.agents[i].paneId;
}

int opcaoAt(const Status &s, const std::string &selectedId, int x, int y) {
    const int i = indexOfId(s, selectedId);
    if (i < 0 || i >= (int)s.agents.size()) return 0;
    if (!bloqueioDe(s, s.agents[i])) return 0;
    if (x < BQ_X || x >= BQ_X + BQ_W) return 0;

    const int total = (int)s.bloqueio.opcoes.size();
    for (int k = 0; k < total; k++) {
        int by = 0, bh = 0;
        if (!bloqueioBotao(k, total, by, bh)) break;
        if (y >= by && y < by + bh) return s.bloqueio.opcoes[k].n;
    }
    return 0;
}

// O bicho do canto superior esquerdo — o botao de girar a tela.
//
// O retangulo e o mesmo nas duas orientacoes porque o bicho mora no mesmo canto
// nas duas, e e MAIOR que o desenho (36x36) de proposito: em pe este gesto e a
// unica saida da tela, ja que la nao ha troca de pagina. Um controle sem
// alternativa nao pode exigir pontaria.
//
// Nao ha guarda de pagina: quem chama e que decide quando perguntar, e o
// cabecalho e o mesmo em todas as paginas.
bool iconeCabecalhoAt(int x, int y) {
    return dentro(alvoIconeCabecalho(), x, y);
}

// Acima da divisoria do cabecalho, que fica em alturas diferentes em pe e
// deitado.
bool cabecalhoAt(int x, int y) {
    (void)x;
    return y >= 0 && y < (display::retrato() ? R_HDR_LINHA : L_HDR_H);
}

// A fileira de bichos — o botao de trocar o ELENCO.
//
// O retangulo sai da largura que a propria turma reportou, e nao de um numero
// fixo: cada tema tem a sua, e o alvo tem que seguir o desenho. Deitado ela
// pisa no rodape; em pe, no topo — as duas posicoes vem das mesmas constantes
// que desenham.
//
// A folga de 6 px em volta e o mesmo motivo do botao de girar: bicho de 40 px
// nao e alvo de dedo. Ela nao encosta no icone do cabecalho porque em pe a
// turma comeca 54 px abaixo dele.
bool turmaAt(int x, int y, int page) {
    const int w = clawd::crewW(), h = clawd::crewH();
    if (w <= 0 || h <= 0 || g_propria) return false;

    // Nas paginas de bicho grande a fileira nao e desenhada, e um toque ali
    // pertence ao que estiver no lugar dela.
    if (paginaDeBicho(page)) return false;
    const bool emPe = display::retrato();

    // Em pe a fileira mora no topo em TODA pagina que a mostra — a inicial e a
    // de contexto usam as mesmas duas constantes, entao o alvo tambem e um so.
    const int bx   = emPe ? R_MARG : 14;
    const int chao = emPe ? R_TURMA_CHAO : SCREEN_H - 8;
    const int folga = 6;
    return x >= bx - folga && x < bx + w + folga &&
           y >= chao - h - folga && y < chao + folga;
}

// O toque caiu no percentual da SEMANA (em pe)? E o atalho para ABRIR a tela
// do Token sem esperar o estouro — para conferir os prazos, ou so ver o bicho.
//
// O alvo e a metade direita da faixa da semana: o numero e o unico conteudo
// daquele canto, e um alvo do tamanho exato do texto exigiria pontaria que um
// atalho nao pode exigir.
// Os retangulos moram em lib/layout, conferidos contra uma foto da tela real
// (ver test/test_alvos). O que fica aqui e a pergunta que so o firmware sabe
// responder: estamos em pe?
// DEITADO o mesmo atalho existe, e o alvo e o ANEL da semana: la a coluna nao
// existe, e o nome da janela esta escrito no miolo do anel. E dele que o pedido
// nasceu — a placa liga deitada, e as duas telas de bicho nunca apareciam.
bool pctSemanaAt(int x, int y) {
    return dentro(!display::retrato() ? alvoAnelSemanaDeitado()
                  : g_propria ? alvoAnelProprio(1) : alvoPctSemana(), x, y);
}

// O gemeo do de cima, na faixa da SESSAO: ele ensaia a tela de RESET. Os dois
// atalhos vivem no mesmo canto de faixas vizinhas de proposito — quem aprendeu
// um acha o outro.
// Deitado ele muda de dono: o anel da SESSAO abre a tela do Clawd dormindo, que
// e a irma da do Token e ate aqui nao tinha atalho nenhum em orientacao alguma
// (ver Acao::AbrirOffline). A tela de reset, que e o ensaio em pe, continua sem
// versao deitada — nao ha o que abrir la.
bool pctSessaoAt(int x, int y) {
    return dentro(!display::retrato() ? alvoAnelSessaoDeitado()
                  : g_propria ? alvoAnelProprio(0) : alvoPctSessao(), x, y);
}

// Versao da P0: sem selecao, mede pela geometria da pergunta em tela cheia.
int perguntaP0At(const Status &s, int x, int y) {
    if (!s.bloqueio.known || s.bloqueio.opcoes.empty()) return 0;
    const int total = (int)s.bloqueio.opcoes.size();
    for (int k = 0; k < total; k++) {
        Alvo a;
        // Os QUATRO lados, e nao so o `y`: com duas colunas, filtrar o x pela
        // faixa inteira e decidir pela altura faria o toque na coluna da
        // direita responder a opcao da esquerda.
        if (!perguntaP0Botao(k, total, a)) break;
        if (dentro(a, x, y)) return s.bloqueio.opcoes[k].n;
    }
    return 0;
}

// ---- Modo terminal ----
// A tela do agente, em tela cheia. E a unica coisa neste painel com mais
// conteudo do que cabe, e por isso a unica que rola.
//
// Sem cor: o texto vem da API em ASCII puro, ja traduzido (ver server/texto.py).
// Ler SGR exigiria um parser e um grid de atributos por celula, e o que se quer
// aqui e ler o que o agente escreveu — nao reproduzir o terminal.
const int TERM_BAR_H = 24;                      // barra de cima, com o botao
const int TERM_X     = 4;
const int TERM_Y     = TERM_BAR_H + 4;
// 6x8 px por celula na fonte base. Estes dois numeros VIAJAM ate a API, que
// quebra as linhas por eles — ver net::terminalAbrir.
const int TERM_CW    = 6;
const int TERM_CH    = 8;
// A barra de rolagem, no rodape. Ela existe porque em pe o terminal nao tem
// outro jeito de andar: deitado o swipe vertical rola, e em pe o mesmo gesto
// disputa com a troca de pagina. Quatro alvos de 76 px, que e o tamanho do
// alvo do bicho do cabecalho — a medida que ja foi calibrada para o dedo.
const int TERM_BARRA_H = 34;

// Botao de sair, no canto superior ESQUERDO. Ali porque e o canto que nao
// compete com nada: o texto comeca abaixo dele, e sair e a unica acao desta
// tela que nao pode falhar em ser encontrada.
const int SAIR_X = 4, SAIR_Y = 2, SAIR_W = 62, SAIR_H = 20;

// A GRADE, medida contra a tela QUE ESTA NA FRENTE.
//
// Estas duas linhas usavam SCREEN_W/SCREEN_H, que sao `#define` da paisagem e
// NAO giram (include/board_pins.h). O terminal nasceu antes do modo em pe e
// ficou pedindo 78 colunas para uma tela de 320 px: o `write` do Arduino_GFX
// faz wrap sozinho ao passar da borda, entao a partir do 53o caractere cada
// linha continuava EM CIMA da seguinte. Era isso que fazia a tela ilegivel, com
// duas camadas de texto no mesmo lugar.
//
// Os dois numeros VIAJAM ate a API, que quebra as linhas por eles (ver
// net::terminalAbrir e server/sgr.py) — errar aqui erra dos dois lados.
int termCols() { return (display::telaW() - TERM_X * 2) / TERM_CW; }
int termRows() { return (display::telaH() - TERM_Y - TERM_BARRA_H) / TERM_CH; }

// A PALETA que o parser resolve. Sao as 16 cores do terminal em RGB888, mais o
// par de frente e fundo padrao — o `term_parse` aplica bold, dim e reverse
// sobre elas e devolve a cor final de cada run, entao o laco de desenho nao
// precisa saber o que 38;5;9 significa.
//
// Os valores acompanham a paleta do painel (BG, FG e as cores do herdr): uma
// tela de terminal com cor propria dentro de um painel que tem a sua brigaria
// com tudo o resto, e o que se quer aqui e ler o que o agente escreveu.
const term_palette_t TERM_PAL = {
    {
        0x0c0e12, 0xeb5555, 0x40c878, 0xe6be46,
        0x6f9fd8, 0x9a7fd0, 0x5f9ea8, 0xebeef2,
        0x303642, 0xff7b7b, 0x6fe89c, 0xffd76b,
        0x93bdf0, 0xb9a1e0, 0x87c4cd, 0xffffff,
    },
    0xebeef2,   // default_fg — o FG do painel
    0x0c0e12,   // default_bg — o BG do painel
};

// RGB888 (o que o parser devolve) para RGB565 (o que o canvas quer).
uint16_t de888(uint32_t c) {
    return RGB565((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

// O grid vive na PSRAM e SO enquanto a tela de terminal esta aberta. Sao ~24 KB
// com os tetos desta tela (ver lib/termparse/term_parse.h) — muito para a RAM
// interna, que ja carrega o framebuffer, e desperdicio para ficar residente
// numa tela que quase nunca esta aberta.
term_grid_t *g_grid = nullptr;

bool gridPronto() {
    if (g_grid) return true;
    g_grid = (term_grid_t *)ps_malloc(sizeof(term_grid_t));
    if (!g_grid) Serial.println("terminal: sem PSRAM para o grid — tela sem cor");
    return g_grid != nullptr;
}

void gridSoltar() {
    if (!g_grid) return;
    free(g_grid);
    g_grid = nullptr;
}

// A barra de rolagem do rodape. Quatro alvos iguais, e o indice de cada um e o
// que `terminalBotaoAt` devolve.
const char *TERM_BOTOES[] = {"TOPO", "^", "v", "FIM"};
const int   TERM_N_BOT    = 4;

void terminalBotao(Arduino_Canvas *g, int i, int &bx, int &bw) {
    const int W = display::telaW();
    const int marg = 4, gap = 4;
    bw = (W - marg * 2 - gap * (TERM_N_BOT - 1)) / TERM_N_BOT;
    bx = marg + i * (bw + gap);
}

void drawTerminal(const std::vector<std::string> &linhas, const char *titulo,
                  bool travado) {
    Arduino_Canvas *g = display::canvas();
    const int W = display::telaW(), H = display::telaH();
    g->fillScreen(BG);

    g->fillRoundRect(SAIR_X, SAIR_Y, SAIR_W, SAIR_H, 5, CARD);
    g->drawRoundRect(SAIR_X, SAIR_Y, SAIR_W, SAIR_H, 5, LARANJA);
    g->setTextColor(LARANJA);
    g->setTextSize(1);
    g->setCursor(SAIR_X + 9, SAIR_Y + 7);
    g->print("< SAIR");

    if (titulo && titulo[0]) {
        g->setTextColor(FG);
        g->setTextSize(1);
        g->setCursor(SAIR_X + SAIR_W + 10, SAIR_Y + 7);
        g->print(titulo);
    }

    // Sem a trava, o texto chega na largura do host e a tela vira uma sopa de
    // linhas quebradas. Dizer o motivo e o que separa "esta quebrado" de "falta
    // uma peca do outro lado" — e a segunda e acionavel.
    const int rows = termRows();
    if (!linhas.empty() && !travado) {
        const char *aviso = "SEM AJUSTE DE LARGURA";
        g->setTextColor(C_YELL);
        g->setTextSize(1);
        g->setCursor(W - 8 - (int)strlen(aviso) * 6, SAIR_Y + 7);
        g->print(aviso);
    }

    g->drawFastHLine(0, TERM_BAR_H, W, TRACK);

    if (linhas.empty()) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(TERM_X + 4, TERM_Y + 12);
        g->print("lendo a tela do agente...");
        display::flush();
        return;
    }

    // O TEXTO, COM COR. Cada linha chega da API ja em ASCII, ja cortada em
    // `termCols()` colunas e com o SGR reaberto no comeco (ver server/sgr.py),
    // entao ela pode ser parseada sozinha — o que importa aqui, porque a janela
    // rolada nao traz as linhas de cima.
    //
    // `setTextWrap(false)` e a segunda metade do conserto do estouro: com a
    // grade certa nada deveria passar da borda, mas um caractere a mais fazia o
    // Arduino_GFX pular de linha sozinho e escrever POR CIMA da seguinte. Sem o
    // wrap, o que nao cabe simplesmente nao aparece — que e o comportamento
    // certo para uma tela que ja foi cortada do outro lado.
    g->setTextSize(1);
    g->setTextWrap(false);
    const int cols = termCols();
    const bool comCor = gridPronto();

    for (size_t i = 0; i < linhas.size() && (int)i < rows; i++) {
        const std::string &l = linhas[i];
        if (l.empty()) continue;
        const int ly = TERM_Y + (int)i * TERM_CH;

        if (!comCor) {
            // Sem PSRAM para o grid: escreve cru, pulando os escapes. Feio, mas
            // legivel — e melhor que uma tela preta.
            int c = 0;
            for (size_t k = 0; k < l.size() && c < cols; k++) {
                if (l[k] == 0x1B) {                 // pula ESC [ ... letra
                    while (++k < l.size() && !isalpha((unsigned char)l[k])) {}
                    continue;
                }
                g->setTextColor(FG);
                g->setCursor(TERM_X + c * TERM_CW, ly);
                int gasto = 0;
                const uint8_t b = cp437::proximo(l.c_str() + k, l.size() - k,
                                                 gasto);
                if (!b) break;
                g->write((char)b);
                k += gasto - 1;          // o `k++` do laco fecha a conta
                c++;
            }
            continue;
        }

        if (term_parse(l.c_str(), g_grid, &TERM_PAL) < 1) continue;
        const term_line_t &tl = g_grid->lines[0];
        int col = 0;
        for (int r = 0; r < tl.run_count && col < cols; r++) {
            const term_run_t &run = g_grid->runs[tl.run_start + r];
            const char *txt = &g_grid->text[run.text_off];
            const int x = TERM_X + col * TERM_CW;
            int n = run.cols;
            if (col + n > cols) n = cols - col;

            // O fundo vem ANTES do texto, e so quando ele difere do padrao: o
            // parser marca isso na flag para o laco nao pintar a tela inteira
            // de retangulos que ninguem ve.
            if (run.flags & TERM_F_HAS_BG)
                g->fillRect(x, ly, n * TERM_CW, TERM_CH, de888(run.bg));

            g->setTextColor(de888(run.fg));
            g->setCursor(x, ly);
            // UMA COLUNA POR CARACTERE, e nao por byte: o desenho de caixa
            // chega em UTF-8 de tres bytes e a fonte o tem em UM (ver
            // lib/cp437). Escrever byte a byte aqui desenharia tres glifos de
            // lixo e empurraria o resto da linha — que e exatamente o que a
            // reducao a `-|+` existia para evitar, e agora nao precisa mais.
            {
                const size_t bytes = strlen(txt);
                size_t k = 0;
                for (int c = 0; c < n && k < bytes; c++) {
                    int gasto = 0;
                    const uint8_t b = cp437::proximo(txt + k, bytes - k, gasto);
                    if (!b) break;
                    g->write((char)b);
                    k += gasto;
                }
            }

            // Sublinhado e riscado a fonte da grade nao tem: viram um filete,
            // que e o que a mesma fonte faria se tivesse o glifo.
            if (run.flags & TERM_F_UNDERLINE)
                g->drawFastHLine(x, ly + TERM_CH - 1, n * TERM_CW, de888(run.fg));
            if (run.flags & TERM_F_STRIKE)
                g->drawFastHLine(x, ly + TERM_CH / 2, n * TERM_CW, de888(run.fg));
            col += n;
        }
    }
    g->setTextWrap(true);

    // A BARRA DE ROLAGEM. Em pe ela e o unico jeito de andar no texto: deitado
    // o swipe vertical rola, e em pe o mesmo gesto disputa com a troca de
    // pagina — a lista da primeira tela ja ensinou que quem perde essa disputa
    // fica sem alvo nenhum.
    g->drawFastHLine(0, H - TERM_BARRA_H, W, TRACK);
    g->fillRect(0, H - TERM_BARRA_H + 1, W, TERM_BARRA_H - 1, CARD);
    for (int i = 0; i < TERM_N_BOT; i++) {
        int bx = 0, bw = 0;
        terminalBotao(g, i, bx, bw);
        const int by = H - TERM_BARRA_H + 5, bh = TERM_BARRA_H - 10;
        g->fillRoundRect(bx, by, bw, bh, 5, BG);
        g->drawRoundRect(bx, by, bw, bh, 5, TRACK);
        const char *rot = TERM_BOTOES[i];
        g->setTextColor(FG);
        g->setTextSize(1);
        g->setCursor(bx + (bw - (int)strlen(rot) * 6) / 2, by + (bh - 8) / 2);
        g->print(rot);
    }
    display::flush();
}

// Qual botao da barra esta em (x,y). -1 fora dela.
int terminalBotaoAt(int x, int y) {
    const int H = display::telaH();
    if (y < H - TERM_BARRA_H) return -1;
    for (int i = 0; i < TERM_N_BOT; i++) {
        int bx = 0, bw = 0;
        terminalBotao(display::canvas(), i, bx, bw);
        if (x >= bx && x < bx + bw) return i;
    }
    return -1;
}

bool terminalSairAt(int x, int y) {
    // Alvo maior que o desenho: o botao mede 62x20 e um dedo cobre bem mais do
    // que isso. Sair e a acao que nao pode exigir pontaria.
    return x < SAIR_X + SAIR_W + 20 && y < SAIR_Y + SAIR_H + 12;
}

void drawMessage(const char *title, const char *detail) {
    g_stale = false;
    Arduino_Canvas *g = display::canvas();
    g->fillScreen(BG);
    g->setTextColor(FG);
    g->setTextSize(3);
    g->setCursor(20, 130);
    g->print(title);
    if (detail && detail[0]) {
        g->setTextColor(MUTED);
        g->setTextSize(1);
        g->setCursor(20, 170);
        g->print(detail);
    }
    display::flush();
}

// ---- O PAINEL DE AJUSTES ----
// A geometria (e o toque) moram em lib/ajustes; aqui so a tinta.

namespace {

ValoresAjustes g_valores;

// A pagina por baixo recua ~3/4 do caminho ate o fundo, direto no framebuffer:
// um quarto de cada canal mais tres quartos do BG, com deslocamento e mascara em
// vez de divisao. Sao 150 mil pixels, e `misturar` pixel a pixel custaria umas
// dez vezes mais para o mesmo cinza.
//
// A tela INTEIRA, e nao so o que fica fora do painel: o painel e pintado por
// cima logo em seguida, e recortar a regiao em coordenadas de painel (que giram
// com a tela) seria conta a mais para nao economizar nada que se veja.
void esmaecerQuadro(Arduino_Canvas *g) {
    uint16_t *fb = g->getFramebuffer();
    if (!fb) return;
    const uint16_t tresQuartosDoFundo = BG - ((BG >> 2) & 0x39E7);
    const int n = display::quadroW() * display::quadroH();
    for (int i = 0; i < n; i++)
        fb[i] = ((fb[i] >> 2) & 0x39E7) + tresQuartosDoFundo;
}

// Um botao do painel: aceso, ganha a cor por baixo e a moldura; apagado, e um
// SUBCARD com texto MUTED — o mesmo par de estados da maquete F1.
void drawBotaoAjuste(Arduino_Canvas *g, int id, const char *rotulo,
                     const std::string &apoio, bool aceso, uint16_t cor) {
    const Alvo b = ::ajustes::botao(id, display::retrato());
    g->fillRoundRect(b.x, b.y, b.w, b.h, 10,
                     aceso ? misturar(CARD, cor, 14, 48) : SUBCARD);
    if (aceso) g->drawRoundRect(b.x, b.y, b.w, b.h, 10, cor);
    g->setTextColor(aceso ? FG : MUTED);
    g->setTextSize(2);
    g->setCursor(b.x + 12, b.y + 12);
    g->print(rotulo);
    g->setTextColor(aceso ? cor : MUTED);
    g->setTextSize(1);
    g->setCursor(b.x + 12, b.y + 38);
    g->print(apoio.c_str());
}

}  // namespace

void valoresAjustes(const ValoresAjustes &v) { g_valores = v; }

// O menu de temas: um lote por tema, desenhado com ele, e aceso o que esta escolhido.
void drawTemas(Arduino_Canvas *g) {
    const int emCena = g_tema, propria = g_propria;
    g->fillScreen(BG);
    g->setTextSize(2);
    escrever(g, R_MARG, 10, "TEMA", FG);
    g->setTextSize(1);
    const std::string volta = "para cima fecha";
    escrever(g, display::telaW() - R_MARG - (int)volta.size() * 6, 14, volta, MUTED);
    Agent a;
    a.agent = "claude";
    for (int k = 0; k < aj::TEMAS_TELA; k++) {
        const bool aceso = k == g_escolha;
        const Tema &t = TEMAS[aceso ? RODA : PARADO];
        const Alvo q = aj::quadroDoTema(k, display::retrato());
        Lote l(q, q.x, 2);
        l.wRua   = q.w;
        l.larga  = false;
        l.chao   = q.h - 22;
        l.topo   = 9;
        l.poste  = q.w - 34;
        l.bicho  = l.poste - 74;
        if (aj::telaPropria(k)) {
            g_tema = aj::NORMAL;
            drawAmostraPropria(g, q, l.chao, k, a);
            if (aceso) g->drawRoundRect(q.x, q.y, q.w, q.h, 5, t.lampada);
        } else {
            g_tema = k == aj::AUTO ? g_doDia : k;
            Fundo(l, t, aceso ? 100 : 0).pintar(g, 0, 0, q.w, q.h);
            drawLua(g, q.x + q.w - 15, q.y + 12, 7);
            drawPoste(g, l, t, aceso, aceso);
            drawBicho(g, l.x + l.bicho, l.y + l.chao - 44, 2, a, RODA, false);
            drawMonte(g, l.x + 2, l.y + l.chao, l.w - 4, 2);
        }
        drawPlaca(g, l, k == aj::AUTO ? "Auto pela data" : aj::nomeDoTema(k),
                  aceso ? RGB565(12, 8, 10) : FG, t.borda, aceso ? &t : nullptr, false);
    }
    g_tema    = emCena;
    g_propria = propria;
}

void drawAjustes(Arduino_Canvas *g) {
    if (g_temas) { drawTemas(g); return; }
    const bool emPe = display::retrato();
    const ValoresAjustes &v = g_valores;
    esmaecerQuadro(g);

    // O painel DESCE do cabecalho: a borda de cima fica fora da tela, e so os
    // cantos de baixo aparecem arredondados. A alca embaixo diz por onde ele
    // volta (arrastar para cima).
    const Alvo p = ::ajustes::painel(emPe);
    g->fillRoundRect(p.x, p.y - 10, p.w, p.h + 10, 12, CARD);
    g->fillRoundRect(p.x + p.w / 2 - 20, p.y + p.h - 8, 40, 4, 2, TRACK);

    g->setTextColor(MUTED);
    g->setTextSize(1);
    g->setCursor(p.x + 14, p.y + 12);
    g->print("AJUSTES");

    g->setTextColor(FG);
    g->setTextSize(2);
    g->setCursor(p.x + 14, p.y + 36);
    g->print("BRILHO");
    for (int d = 0; d < ::ajustes::DEGRAUS; d++) {
        const Alvo q = ::ajustes::quadradoDoDegrau(d, emPe);
        g->fillRoundRect(q.x, q.y, q.w, q.h, 4, d <= v.degrau ? LARANJA : TRACK);
    }

    char falta[16];
    snprintf(falta, sizeof(falta), "falta %dm", v.silencioMin);
    drawBotaoAjuste(g, ::ajustes::SOM, "SOM", "pronto e espera", v.som, C_GREEN);
    drawBotaoAjuste(g, ::ajustes::NOITE, "NOITE", "auto 23h-07h", v.noite, H_DONE);
    drawBotaoAjuste(g, ::ajustes::GIRAR, "GIRAR", emPe ? "em pe" : "deitada",
                    false, MUTED);
    drawBotaoAjuste(g, ::ajustes::SILENCIO, "SILENCIO",
                    v.silencioMin > 0 ? falta : "por 1 hora",
                    v.silencioMin > 0, C_YELL);
    drawBotaoAjuste(g, ::ajustes::FOTO, "FOTO", "manda ao PC", false, MUTED);
    drawBotaoAjuste(g, ::ajustes::WIFI, "Wi-Fi",
                    ::ajustes::textoDoSinal(v.wifi, v.rssi),
                    ::ajustes::sinalFraco(v.wifi, v.rssi), C_YELL);
    drawBotaoAjuste(g, ::ajustes::TEMA, "TEMA",
                    g_escolha == aj::AUTO ? std::string("auto: ") + aj::nomeDoTema(g_doDia)
                                          : aj::nomeDoTema(g_escolha), false, MUTED);
}

int ajusteAt(int x, int y) {
    return g_temas ? aj::temaNoPonto(x, y, display::retrato())
                   : aj::noPonto(x, y, display::retrato());
}

// ---- O MODO NOITE ----
// A maquete F2: fundo preto, a hora grande em laranja e os dois limites.
// Deitada, a turma dorme embaixo: um quadro parado dela, a meia luz — a noite
// nao anima nada. Sem linha de estado: a noite so vem sem sessao (ver
// ajustes::telaDeNoite), entao nao ha estado a dizer.
//
// Devolve se DESENHOU. A tela so muda quando um dos textos (ou o dado ficar
// velho) muda: o poll chega a cada 2 s e redesenhar o mesmo quadro seriam
// ~50 ms de flush por nada. Enquanto ela esta no ar ninguem mais pinta o canvas
// (as animacoes param, ver o laco), entao o quadro de antes continua la, inteiro.
//
// DADO VELHO TAMBEM AQUI: com o PC dormindo — o caso comum de madrugada — os
// numeros param, e os limites apagam um tom para dizer isso.
bool drawNoite(Arduino_Canvas *g, const Status &s, int staleSeconds) {
    const bool velho = staleSeconds > 0;
    const std::string hm   = s.clock.known ? s.clock.hm : "";
    const std::string lim  = "SESSAO " + pctText(s.session) +
                             "    SEMANA " + pctText(s.week);
    const std::string visto = hm + "|" + lim + (velho ? "|velho" : "");
    if (visto == g_noiteVisto) return false;
    g_noiteVisto = visto;

    const uint16_t PRETO = RGB565_BLACK;
    const int W = display::telaW();
    // Em pe o mesmo bloco, centrado na altura maior.
    const int oy = (display::telaH() - SCREEN_H) / 2;
    g->fillScreen(PRETO);

    // A turma a metade do brilho. O quadro inteiro e escurecido de uma vez,
    // ANTES dos textos: o preto continua preto, e so o que foi desenhado ate
    // aqui (a fileira) apaga. Em pe a maquete nao tem turma.
    //
    // O escuro da noite e quase todo do BACKLIGHT (BRILHO_NOITE). As cores
    // ficaram so um degrau abaixo das do dia, para a hora mandar: somar as duas
    // quedas por inteiro (um quarto da turma, 30% dos limites) deixava a tela
    // quase invisivel. Cor mais forte nao ilumina o quarto: o preto continua
    // preto, so o traco acende.
    if (!display::retrato() && clawd::crewW()) {
        clawd::drawCrewInto(g, (W - clawd::crewW()) / 2, SCREEN_H - 8);
        uint16_t *fb = g->getFramebuffer();
        const int n = display::quadroW() * display::quadroH();
        for (int i = 0; fb && i < n; i++) fb[i] = (fb[i] >> 1) & 0x7BEF;
    }

    g->setTextSize(8);
    g->setTextColor(LARANJA);
    g->setCursor((W - (int)hm.size() * 48) / 2, oy + 70);
    g->print(hm.c_str());

    g->setTextSize(2);
    g->setTextColor(misturar(PRETO, velho ? MUTED : FG, 60, 100));
    g->setCursor((W - (int)lim.size() * 12) / 2, oy + 160);
    g->print(lim.c_str());
    return true;
}

}
