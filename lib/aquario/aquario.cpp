#include "aquario.h"
#include <math.h>

namespace aquario {
namespace {

float acaso(Cena &c, float de, float ate) {
    uint32_t x = c.sorte;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c.sorte = x;
    return de + (ate - de) * (float)(x % 10000) / 10000.0f;
}

void nascerBolha(Cena &c, Bolha &b, bool emQualquerAltura) {
    // Duas fontes na areia, como a pedra porosa de um aquario de verdade.
    const float fonte = acaso(c, 0, 1) < 0.5f ? c.w * 0.22f : c.w * 0.78f;
    b.x  = fonte + acaso(c, -6, 6);
    b.y  = emQualquerAltura ? acaso(c, 0, (float)c.areia) : (float)c.areia;
    b.vy = acaso(c, 25, 55);
    b.r  = (int)acaso(c, 2, 5);
}

}  // namespace

void iniciar(Cena &c, int w, int h, uint32_t semente) {
    c.w = w;
    c.h = h;
    c.areia = h - h / 8;
    c.t = 0;
    c.sorte = semente ? semente : 1;
    c.peixes.assign(PEIXES, Peixe());
    for (int i = 0; i < PEIXES; i++) {
        Peixe &p = c.peixes[i];
        p.tam  = (int)acaso(c, 7, 16);
        p.x    = acaso(c, p.tam * 2.0f, w - p.tam * 2.0f);
        p.base = acaso(c, h * 0.10f, c.areia - p.tam * 2.0f);
        p.y    = p.base;
        p.vx   = acaso(c, 15, 45) * (acaso(c, 0, 1) < 0.5f ? -1 : 1);
        p.fase = acaso(c, 0, 6.28f);
        p.cor  = i % CORES;
    }
    c.bolhas.assign(BOLHAS, Bolha());
    for (Bolha &b : c.bolhas) nascerBolha(c, b, true);
}

void avancar(Cena &c, float dt) {
    c.t += dt;
    for (Peixe &p : c.peixes) {
        p.x += p.vx * dt;
        // O corpo mais o rabo (~1,7 tam) ficam dentro: vira antes de sumir.
        const float borda = p.tam * 1.8f;
        if (p.x < borda && p.vx < 0) p.vx = -p.vx;
        if (p.x > c.w - borda && p.vx > 0) p.vx = -p.vx;
        if (p.x < borda) p.x = borda;
        if (p.x > c.w - borda) p.x = c.w - borda;
        p.y = p.base + 6.0f * sinf(c.t * 1.3f + p.fase);
    }
    for (Bolha &b : c.bolhas) {
        b.y -= b.vy * dt;
        b.x += 0.4f * sinf(c.t * 4.0f + b.vy);
        if (b.y < -b.r) nascerBolha(c, b, false);
    }
}

}  // namespace aquario
