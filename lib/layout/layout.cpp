#include "layout.h"

int prefixColumns(int x, int w, int margin, int screenW) {
    if (w <= 0 || screenW <= 0) return 0;
    if (x < 0) x = 0;
    if (margin < 0) margin = 0;

    // long: x+w+margin com valores absurdos estouraria int, e o grampeamento
    // logo abaixo so funciona se a soma sobreviver ate ele.
    const long fim = (long)x + w + margin;
    if (fim <= 0) return 0;
    if (fim >= screenW) return screenW;
    return (int)fim;
}

int rowWidth(const int *widths, int count, int gap) {
    if (!widths || count <= 0) return 0;
    if (gap < 0) gap = 0;

    int total = 0, vistos = 0;
    for (int i = 0; i < count; i++) {
        if (widths[i] <= 0) continue;     // slot vazio nao ocupa nem vao
        if (vistos) total += gap;
        total += widths[i];
        vistos++;
    }
    return total;
}

int rowSlotX(const int *widths, int count, int gap, int index, int x0) {
    if (!widths || index <= 0 || index >= count) return x0;
    // A largura de tudo que vem ANTES, com o vao que separa do slot pedido.
    const int antes = rowWidth(widths, index, gap);
    if (antes <= 0) return x0;            // nada antes: comeca na borda
    if (widths[index] <= 0) return x0 + antes;
    return x0 + antes + (gap < 0 ? 0 : gap);
}

int evenSlotX(int faixaW, int count, int index, int x0) {
    if (count <= 0 || faixaW <= 0) return x0;
    if (index <= 0) return x0;
    if (index >= count) index = count - 1;
    return x0 + (int)((long)index * faixaW / count);
}

int evenSlotW(int faixaW, int count, int index) {
    if (count <= 0 || faixaW <= 0) return 0;
    if (index < 0) index = 0;
    if (index >= count) index = count - 1;
    // A diferenca entre o inicio da PROXIMA fatia e o desta, para que o resto da
    // divisao caia dentro de alguma fatia em vez de sumir no fim da faixa.
    const long ini = (long)index * faixaW / count;
    const long fim = (long)(index + 1) * faixaW / count;
    return (int)(fim - ini);
}

int centerIn(int slotX, int slotW, int w) {
    if (w >= slotW) return slotX;
    return slotX + (slotW - w) / 2;
}

void fatiasDaBarra(const float *custos, int n, int largura, int minW, int *out) {
    float total = 0;
    int vivas = 0, ultima = -1;
    for (int i = 0; i < n; i++) {
        out[i] = 0;
        if (custos[i] > 0) { total += custos[i]; vivas++; ultima = i; }
    }
    const int resto = largura - vivas * minW;
    if (!vivas || resto < 0) return;

    int usado = 0;
    for (int i = 0; i < ultima; i++) {
        if (custos[i] <= 0) continue;
        out[i] = minW + (int)(resto * custos[i] / total);
        usado += out[i];
    }
    out[ultima] = largura - usado;
}

int linhaFilaAt(int y, int quantos) {
    if (quantos > FILA_MAX) quantos = FILA_MAX;
    if (quantos <= 0 || y < FILA_Y0) return -1;
    const int i = (y - FILA_Y0) / FILA_PASSO;
    if (i >= quantos) return -1;
    if ((y - FILA_Y0) - i * FILA_PASSO >= FILA_ALT) return -1;
    return i;
}

int breakAt(const char *txt, int cols) {
    if (!txt) return 0;
    int len = 0;
    while (txt[len]) len++;
    if (cols <= 0) return 0;
    if (len <= cols) return len;

    // Do limite para tras: o ultimo espaco que ainda cabe. `cols` entra na
    // busca de proposito — um espaco EXATAMENTE ali quebra sem sobrar nada
    // pendurado.
    for (int i = cols; i > 0; i--)
        if (txt[i] == ' ') return i;
    return cols;
}

// ---- Os alvos de toque da tela em pe ----
//
// As MESMAS constantes que o desenho usa (ver as R_* em src/ui.cpp). Elas foram
// repetidas aqui em vez de importadas porque `board_pins.h` e do firmware e nao
// compila no PC — e um alvo que so existe no lugar certo quando ninguem mexe nas
// duas copias nao valeria o teste. Por isso `test_alvos` confere os numeros
// contra uma FOTO da tela real: se o desenho mudar e o alvo nao, a medida
// denuncia.
namespace {

const int PAINEL_W  = 320;   // largura nativa do painel (retrato)
const int MARG      = 14;
const int LIM_Y     = 114;   // teto das duas colunas de limite
const int LIM_H     = 98;    // altura de cada coluna
const int LIM_W     = 143;   // largura de cada coluna
const int LIM_GAP   = 6;     // 14 + 143 + 6 + 143 + 14 = 320
// 180 e nao 76: na tela nova o canto superior esquerdo deixou de ser o bicho e
// passou a ser o NOME, que mede 162 px em corpo 3. Um alvo do tamanho do bicho
// cobria as quatro primeiras letras e o dedo caia fora nas outras cinco — num
// controle que e a UNICA saida do modo em pe.
//
// 180 e o nome mais folga, e para antes da HORA (que comeca em 186): o
// cabecalho inteiro menos o relogio. Nas paginas que ainda mostram o bicho ali
// o alvo so ficou generoso, que e o que ele sempre foi de proposito.
const int GIRO_W    = 180;
const int GIRO_H    = 46;

// A SEMANA deixou de ficar ABAIXO da sessao e passou a ficar AO LADO dela.
int xDaSemana() { return MARG + LIM_W + LIM_GAP; }       // 163

// ---- E as da tela DEITADA, espelhadas de drawDeitadaNova ----
// A mesma conta que o desenho faz: cada grupo (anel + vao + coluna de texto)
// centrado na metade que lhe cabe.
const int TELA_W    = 480;
const int ANEL_R    = 68;    // L_ANEL_R1
const int ANEL_CY_L = 118;   // L_ANEL_CY
const int ANEL_GAP  = 10;    // L_ANEL_GAP
const int TXT_W     = 76;    // L_TXT_W

int cxDoAnel(int qual) {      // 0 = sessao (esquerda), 1 = semana (direita)
    const int metade = (TELA_W - MARG * 2) / 2;
    const int grupo  = ANEL_R * 2 + ANEL_GAP + TXT_W;
    const int folga  = (metade - grupo) / 2;
    return MARG + metade * qual + folga + ANEL_R;
}

Alvo anelDeitado(int qual) {
    return Alvo{cxDoAnel(qual) - ANEL_R, ANEL_CY_L - ANEL_R,
                ANEL_R * 2, ANEL_R * 2};
}

}   // namespace

bool dentro(const Alvo &a, int x, int y) {
    return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h;
}

Alvo alvoIconeCabecalho() { return Alvo{0, 0, GIRO_W, GIRO_H}; }

// A ALTURA e a coluna INTEIRA, e nao um recorte dela como era nas faixas.
// La o alvo pegava 40 dos 70 px porque duas faixas empilhadas dividiam a mesma
// vertical e um alvo alto demais invadiria a vizinha. Em coluna as vizinhas
// estao lado a lado: a divisao que importa e horizontal, e a vertical fica
// inteira para o dedo — 98 px em vez de 40, num painel que se toca em pe.
Alvo alvoPctSessao() {
    return Alvo{MARG + LIM_W / 2, LIM_Y, LIM_W - LIM_W / 2, LIM_H};
}

Alvo alvoPctSemana() {
    return Alvo{xDaSemana() + LIM_W / 2, LIM_Y, LIM_W - LIM_W / 2, LIM_H};
}

Alvo alvoAnelSessaoDeitado() { return anelDeitado(0); }
Alvo alvoAnelSemanaDeitado() { return anelDeitado(1); }

Escala escalaParaCaber(int w, int h, int caixaW, int caixaH) {
    if (w <= 0 || h <= 0 || caixaW <= 0 || caixaH <= 0) return Escala();
    // A dimensao que APERTA primeiro manda. Comparadas em produto cruzado para
    // nao passar por ponto flutuante: caixaW/w <= caixaH/h vira
    // caixaW*h <= caixaH*w.
    if ((long)caixaW * h <= (long)caixaH * w) return Escala{caixaW, w};
    return Escala{caixaH, h};
}

int gradeColunas(int total, bool deitado) {
    return (deitado && total >= 4) ? 2 : 1;
}

bool gradeCelula(const Grade &g, int i, int total, Alvo &out) {
    if (total <= 0 || i < 0 || i >= total) return false;

    const int cols   = g.cols < 1 ? 1 : g.cols;
    const int linhas = (total + cols - 1) / cols;
    const int alt    = (g.fim - g.topo + g.gap) / linhas - g.gap;
    if (alt < g.altMin) return false;

    const int larg = (g.larg + g.gap) / cols - g.gap;
    if (larg <= 0) return false;

    const int r = i / cols, c = i % cols;
    // Sozinha na ultima fileira: toma a largura inteira em vez de deixar meia
    // tela vazia ao lado.
    const bool sozinha = cols > 1 && r == linhas - 1 && total - r * cols == 1;

    out.x = sozinha ? g.x : g.x + c * (larg + g.gap);
    out.y = g.topo + r * (alt + g.gap);
    out.w = sozinha ? g.larg : larg;
    out.h = alt;
    return true;
}

PalcoGeo geometriaDoPalco(int ativos, int parados, bool emPe) {
    PalcoGeo g;
    const int X = 14, VAO = 4, SEP = 6;     // SEP = entre o palco e a lista
    const int n = ativos > PALCO_MAX ? PALCO_MAX : ativos;
    int  vagas;                             // quantos cartoes a lista comporta
    Alvo vaga;                              // a primeira delas
    int  linhas;                            // por coluna

    if (emPe) {
        const int Y = 228, FIM = 456, W = 292, BAIXO = 26, LINHA = 24;
        // Cartao alto enquanto a lista inteira couber embaixo. Com um so ele e
        // alto sempre: quem corta e a lista, e a ultima vaga diz quantos sao.
        const int  lista = parados ? SEP + (LINHA + VAO) * parados - VAO : 0;
        const bool alto  = n <= 1 ||
                           n * (PALCO_ALT + VAO) - VAO + lista <= FIM - Y;
        const int  alt   = alto ? PALCO_ALT : BAIXO;
        for (int i = 0; i < n; i++)
            g.ativos.push_back({X, Y + i * (alt + VAO), W, alt});
        if (!n) g.apagado = {X, Y, W, alt};
        vaga  = {X, Y + (n ? n : 1) * (alt + VAO) - VAO + SEP, W, LINHA};
        vagas = linhas = (FIM - vaga.y + VAO) / (LINHA + VAO);
    } else {
        // Deitado a lista tem ate duas colunas e o palco fica com o que sobra.
        const int Y = 206, W = 452, COL = 124;
        const int cols = !parados ? 0 : parados > 3 && n <= 1 ? 2 : 1;
        const int larg = W - cols * (COL + SEP);
        const Grade palco = {X, larg, Y, Y + PALCO_ALT, n > 3 ? VAO : SEP, 0,
                             n > 3 ? 2 : n};
        Alvo c;
        for (int i = 0; i < n; i++)
            if (gradeCelula(palco, i, n, c)) g.ativos.push_back(c);
        if (!n) g.apagado = {X, Y, larg, PALCO_ALT};
        // Numa coluna so, quatro cartoes mais baixos e quase colados.
        const bool aperta = cols == 1 && parados > 3;
        vaga   = {X + larg + SEP, Y, COL, aperta ? 13 : 16};
        linhas = aperta ? 4 : 3;
        vagas  = cols * linhas;
    }

    const int passo = vaga.h + (vaga.h < 16 ? 1 : VAO);
    // Sobrou gente: a ultima vaga vira a contagem. Sobrou vaga: tambem, deitado —
    // em pe a lista se conta de olho.
    const int mostra = parados > vagas ? vagas - 1 : parados;
    for (int i = 0; i < vagas && i <= mostra; i++) {
        const Alvo v = {vaga.x + i / linhas * (vaga.w + SEP),
                        vaga.y + i % linhas * passo, vaga.w, vaga.h};
        if (i < mostra)                                g.parados.push_back(v);
        else if (parados && (!emPe || parados > mostra)) g.rotulo = v;
    }
    return g;
}

int recuoDaBorda(int i, int n) {
    static const int CANTO[] = {5, 3, 2, 1, 1};
    const int d = i < n - 1 - i ? i : n - 1 - i;
    return d < 5 ? CANTO[d] : 0;
}

// Cada lado leva o canto que vem antes dele: comeca na diagonal (o ponto 2, que
// os dois lados dividem) e para um antes da diagonal seguinte.
int perimetro(int w, int h) { return 2 * (w - 5 + h - 5); }

void pontoDaBorda(int k, int w, int h, int &i, int &j) {
    int lado = 0;
    for (; k >= (lado % 2 ? h : w) - 5; lado++) k -= (lado % 2 ? h : w) - 5;
    const int n = lado % 2 ? h : w, t = k + 2, fundo = recuoDaBorda(t, n);
    switch (lado) {
        case 0:  i = t;             j = fundo;         break;
        case 1:  i = w - 1 - fundo; j = t;             break;
        case 2:  i = w - 1 - t;     j = h - 1 - fundo; break;
        default: i = fundo;         j = h - 1 - t;     break;
    }
}
