#include "cobrinha.h"
#include <stdlib.h>

namespace cobrinha {
namespace {

const int DIRS[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

uint32_t sortear(Jogo &j) {
    uint32_t x = j.sorte;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return j.sorte = x;
}

bool dentro(const Jogo &j, Ponto p) {
    return p.x >= 0 && p.y >= 0 && p.x < j.w && p.y < j.h;
}

bool igual(Ponto a, Ponto b) { return a.x == b.x && a.y == b.y; }

// Quantas casas a frente de `a`, andando pelo circuito, fica `b`.
int distancia(const Jogo &j, Ponto a, Ponto b) {
    const int n = j.w * j.h;
    return (j.ordem[b.y * j.w + b.x] - j.ordem[a.y * j.w + a.x] + n) % n;
}

// O circuito sorteado. Uma arvore aleatoria (Prim com fronteira sorteada) na
// grade de blocos 2x2; o circuito e o contorno dela. Cada casa do bloco tem um
// passo padrao que gira o bloco (TL desce, BL vai a direita, BR sobe, TR vai a
// esquerda), e onde a arvore liga dois blocos o passo atravessa para o vizinho.
// Arvore geradora = um circuito so, cobrindo tudo.
void montarCircuito(Jogo &j) {
    const int bw = j.w / 2, bh = j.h / 2, nb = bw * bh;
    // As ligacoes de cada bloco: bit 0 direita, 1 baixo, 2 esquerda, 3 cima.
    std::vector<uint8_t> liga(nb, 0), naArvore(nb, 0);
    std::vector<int> fronteira;   // aresta = bloco*4 + direcao
    auto entrar = [&](int b) {
        naArvore[b] = 1;
        for (int d = 0; d < 4; d++) fronteira.push_back(b * 4 + d);
    };
    entrar((int)(sortear(j) % (uint32_t)nb));
    while (!fronteira.empty()) {
        const size_t k = sortear(j) % fronteira.size();
        const int a = fronteira[k] / 4, d = fronteira[k] % 4;
        fronteira[k] = fronteira.back();
        fronteira.pop_back();
        const int x = a % bw + DIRS[d][0], y = a / bw + DIRS[d][1];
        if (x < 0 || y < 0 || x >= bw || y >= bh || naArvore[y * bw + x]) continue;
        liga[a] |= 1 << d;
        liga[y * bw + x] |= 1 << ((d + 2) % 4);
        entrar(y * bw + x);
    }

    j.ordem.assign(j.w * j.h, 0);
    Ponto p{0, 0};
    for (int k = 0; k < j.w * j.h; k++) {
        j.ordem[p.y * j.w + p.x] = k;
        const uint8_t l = liga[(p.y / 2) * bw + p.x / 2];
        const int lx = p.x % 2, ly = p.y % 2;
        if (!lx && !ly)     { if (l & 4) p.x--; else p.y++; }   // TL
        else if (!lx && ly) { if (l & 2) p.y++; else p.x++; }   // BL
        else if (lx && ly)  { if (l & 1) p.x++; else p.y--; }   // BR
        else                { if (l & 8) p.y--; else p.x--; }   // TR
    }
}

bool noCorpo(const Jogo &j, Ponto p, bool contaCauda) {
    const size_t n = j.corpo.size() - (contaCauda ? 0 : 1);
    for (size_t i = 0; i < n; i++)
        if (igual(j.corpo[i], p)) return true;
    return false;
}

// Quantas casas livres se alcancam a partir de `de` — o ultimo recurso de uma
// cobra que saiu do circuito e ficou sem passo seguro.
int espaco(const Jogo &j, Ponto de) {
    std::vector<uint8_t> b(j.w * j.h, 0);
    for (const Ponto &c : j.corpo) b[c.y * j.w + c.x] = 1;
    std::vector<Ponto> pilha{de};
    b[de.y * j.w + de.x] = 1;
    int n = 0;
    while (!pilha.empty()) {
        const Ponto p = pilha.back();
        pilha.pop_back();
        n++;
        for (const auto &d : DIRS) {
            const Ponto c{p.x + d[0], p.y + d[1]};
            if (!dentro(j, c) || b[c.y * j.w + c.x]) continue;
            b[c.y * j.w + c.x] = 1;
            pilha.push_back(c);
        }
    }
    return n;
}

void porComida(Jogo &j) {
    std::vector<uint8_t> ocupada(j.w * j.h, 0);
    for (const Ponto &c : j.corpo) ocupada[c.y * j.w + c.x] = 1;
    int k = (int)(sortear(j) % (uint32_t)(j.w * j.h - (int)j.corpo.size()));
    for (int i = 0; i < j.w * j.h; i++) {
        if (ocupada[i] || k-- != 0) continue;
        j.comida = {i % j.w, i / j.w};
        return;
    }
}

// O passo pela regra: o vizinho que mais avanca no circuito sem passar da
// cauda, com folga para crescer; sem atalho, o proximo do circuito. Com a
// grade mais que meio cheia, nada de atalho — e o que garante a vitoria.
Ponto passoDaRegra(const Jogo &j) {
    const int n = j.w * j.h;
    const Ponto cabeca = j.corpo[0];
    const int dComida = distancia(j, cabeca, j.comida);
    const int dCauda  = distancia(j, cabeca, j.corpo.back());
    const int vazias  = n - (int)j.corpo.size() - 1;
    int corte = dCauda - 3;
    if (vazias < n / 2) {
        corte = 0;
    } else if (dComida < dCauda) {
        corte -= 1;
        if ((dCauda - dComida) * 4 > vazias) corte -= 10;
    }
    if (corte > dComida) corte = dComida;

    Ponto prox = cabeca;
    int melhor = 0;
    for (const auto &d : DIRS) {
        const Ponto c{cabeca.x + d[0], cabeca.y + d[1]};
        if (!dentro(j, c)) continue;
        const int dist = distancia(j, cabeca, c);
        if (dist == 1 && melhor == 0) prox = c;
        if (dist > melhor && dist <= corte && !noCorpo(j, c, true)) {
            melhor = dist;
            prox = c;
        }
    }
    return prox;
}

// O descuido: o vizinho livre mais perto da comida, sem olhar o circuito.
Ponto passoDescuidado(const Jogo &j, Ponto padrao) {
    Ponto prox = padrao;
    int melhor = abs(padrao.x - j.comida.x) + abs(padrao.y - j.comida.y);
    for (const auto &d : DIRS) {
        const Ponto c{j.corpo[0].x + d[0], j.corpo[0].y + d[1]};
        if (!dentro(j, c) || noCorpo(j, c, false)) continue;
        const int dist = abs(c.x - j.comida.x) + abs(c.y - j.comida.y);
        if (dist < melhor) {
            melhor = dist;
            prox = c;
        }
    }
    return prox;
}

}  // namespace

void iniciar(Jogo &j, int w, int h, uint32_t semente, int descuidoPorMilhao) {
    j.w = w;
    j.h = h;
    j.sorte = semente ? semente : 1;
    j.descuidoPorMilhao = descuidoPorMilhao;
    j.fome = 0;
    montarCircuito(j);
    // A cobra nasce em ordem no circuito: tres casas seguidas dele.
    std::vector<Ponto> porOrdem(w * h);
    for (int i = 0; i < w * h; i++) porOrdem[j.ordem[i]] = {i % w, i / w};
    const int s = (int)(sortear(j) % (uint32_t)(w * h));
    j.corpo = {porOrdem[(s + 2) % (w * h)], porOrdem[(s + 1) % (w * h)], porOrdem[s]};
    j.dx = j.corpo[0].x - j.corpo[1].x;
    j.dy = j.corpo[0].y - j.corpo[1].y;
    porComida(j);
}

Resultado passo(Jogo &j) {
    Ponto prox = passoDaRegra(j);
    if ((int)(sortear(j) % 1000000) < j.descuidoPorMilhao)
        prox = passoDescuidado(j, prox);

    // Depois de um descuido o corpo pode atravessar o circuito, e o passo da
    // regra cair nele. Ai vale o lado com mais espaco; sem nenhum, perdeu.
    // (Comendo, a cauda nao sai do lugar: ela conta como corpo.)
    if (noCorpo(j, prox, igual(prox, j.comida)) || igual(prox, j.corpo[0])) {
        int melhor = 0;
        for (const auto &d : DIRS) {
            const Ponto c{j.corpo[0].x + d[0], j.corpo[0].y + d[1]};
            if (!dentro(j, c) || noCorpo(j, c, igual(c, j.comida))) continue;
            const int e = espaco(j, c);
            if (e > melhor) {
                melhor = e;
                prox = c;
            }
        }
        if (melhor == 0) return Resultado::Perdeu;
    }
    // Rodando em volta sem nunca chegar na comida: tambem perdeu.
    if (++j.fome > j.w * j.h * 4) return Resultado::Perdeu;

    j.dx = prox.x - j.corpo[0].x;
    j.dy = prox.y - j.corpo[0].y;
    j.corpo.insert(j.corpo.begin(), prox);
    if (!igual(prox, j.comida)) {
        j.corpo.pop_back();
        return Resultado::Andou;
    }
    j.fome = 0;
    if ((int)j.corpo.size() == j.w * j.h) return Resultado::Venceu;
    porComida(j);
    return Resultado::Comeu;
}

}  // namespace cobrinha
