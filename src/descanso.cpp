#include "descanso.h"
#include <Arduino.h>
#include <esp_random.h>
#include <math.h>
#include <string.h>
#include "display.h"
#include "storage.h"
#include "ui.h"
#include "cobrinha.h"
#include "aquario.h"
#include "view_model.h"   // formatTurno: "45s", "12m05", "1h12"

namespace descanso {
namespace {

int      aberta     = -1;
uint32_t ultimoMs   = 0;
uint32_t ultimoDedo = 0;

cobrinha::Jogo jogo;
aquario::Cena  cena;
// O aquario sem bicho (agua, areia, pedras), pintado uma vez ao abrir. Cada
// quadro comeca copiando isto por cima do canvas, e o degrade nao e refeito.
uint16_t *fundo = nullptr;

const int      CELULA          = 16;    // 20x30 em pe, 30x20 deitado
// Um passo por quadro, sempre no mesmo ritmo: acelerar no fim parecia roteiro.
// Medido no PC (20x30): uma partida vencedora leva ~45 mil passos, ~83 min.
const uint32_t PASSO_COBRA_MS  = 110;
const uint32_t PREMIO_MS       = 6000;
const uint32_t DERROTA_MS      = 2000;   // a batida fica na tela antes de recomecar
const uint32_t PISCA_MS        = 350;
const uint32_t QUADRO_AQUA_MS  = 66;

// O relogio das vitorias. Vive enquanto a placa estiver ligada, nao so
// enquanto a cobrinha estiver na tela: "a ultima vitoria" atravessa as
// visitas. 0 = ainda nao houve.
uint32_t inicioPartidaMs = 0;
uint32_t ultimaVitoriaMs = 0;
uint32_t premioDesdeMs   = 0;   // 0 = jogando
uint32_t perdeuDesdeMs   = 0;   // 0 = jogando
int      partidaS        = 0;   // quanto a partida vencedora levou
int      desdeAnteriorS  = -1;  // -1 = esta foi a primeira vitoria

// A foto crua do cartao (RGB565, little-endian, ja no tamanho da tela — ver
// tools/build_quadro.py), desenhada uma vez. Uma por orientacao, porque o
// canvas gira o desenho mas nao o encaixe.
void abrirFoto() {
    const int w = display::telaW(), h = display::telaH();
    const char *caminho = display::retrato() ? "/clawd/quadro.raw"
                                             : "/clawd/quadro_deitado.raw";
    size_t len = 0;
    uint8_t *buf = storage::readFileToPsram(caminho, len);
    if (!buf || len != (size_t)w * h * 2) {
        // Fica no quadro mesmo assim: o aviso e a tela, e o proximo gesto sai.
        ui::drawMessage("SEM FOTO", caminho);
        free(buf);
        return;
    }
    display::canvas()->draw16bitRGBBitmap(0, 0, (uint16_t *)buf, w, h);
    free(buf);
    display::flush();
}

// ---- A cobrinha ----

void desenharCobrinha() {
    Arduino_Canvas *cv = display::canvas();
    cv->fillScreen(RGB565(8, 14, 10));
    const int ox = (display::telaW() - jogo.w * CELULA) / 2;
    const int oy = (display::telaH() - jogo.h * CELULA) / 2;

    cv->fillCircle(ox + jogo.comida.x * CELULA + CELULA / 2,
                   oy + jogo.comida.y * CELULA + CELULA / 2,
                   CELULA / 2 - 2, RGB565(235, 70, 60));

    // Da cauda para a cabeca, clareando: a cabeca fica por cima e mais viva.
    const int n = (int)jogo.corpo.size();
    for (int i = n - 1; i >= 0; i--) {
        const int tom = 230 - (i * 140) / (n > 1 ? n : 1);
        const cobrinha::Ponto &p = jogo.corpo[i];
        cv->fillRoundRect(ox + p.x * CELULA + 1, oy + p.y * CELULA + 1,
                          CELULA - 2, CELULA - 2, 4,
                          RGB565(tom / 4, tom, tom / 3));
    }

    // Os olhos, virados para onde ela anda.
    const int cx = ox + jogo.corpo[0].x * CELULA + CELULA / 2;
    const int cy = oy + jogo.corpo[0].y * CELULA + CELULA / 2;
    const int fx = jogo.dx * 3, fy = jogo.dy * 3;   // para a frente
    const int lx = -jogo.dy * 4, ly = jogo.dx * 4;  // para o lado
    for (int s = -1; s <= 1; s += 2)
        cv->fillCircle(cx + fx + s * lx, cy + fy + s * ly, 2, RGB565(10, 10, 10));
    display::flush();
}

void escreverCentrado(Arduino_Canvas *cv, const char *txt, int y, int tam,
                      uint16_t cor) {
    cv->setFont();
    cv->setTextSize(tam);
    cv->setTextColor(cor);
    cv->setCursor((display::telaW() - (int)strlen(txt) * 6 * tam) / 2, y);
    cv->print(txt);
}

// O PREMIO: a tela inteira pisca entre ouro e escuro, com a taca no meio, o
// tempo da partida e ha quanto tempo foi a vitoria anterior.
void desenharPremio(bool aceso) {
    Arduino_Canvas *cv = display::canvas();
    const uint16_t ouro   = RGB565(250, 200, 40);
    const uint16_t escuro = RGB565(20, 16, 6);
    const uint16_t fundo = aceso ? ouro : escuro;
    const uint16_t tinta = aceso ? escuro : ouro;
    cv->fillScreen(fundo);

    const int cx = display::telaW() / 2;
    const int topo = display::telaH() / 2 - 120;
    // A taca: o bojo, as alcas, a haste e a base.
    cv->fillCircle(cx - 38, topo + 30, 16, tinta);
    cv->fillCircle(cx + 38, topo + 30, 16, tinta);
    cv->fillCircle(cx - 38, topo + 30, 9, fundo);
    cv->fillCircle(cx + 38, topo + 30, 9, fundo);
    cv->fillRect(cx - 36, topo + 8, 72, 30, tinta);
    cv->fillEllipse(cx, topo + 38, 36, 30, tinta);
    cv->fillRect(cx - 6, topo + 60, 12, 22, tinta);
    cv->fillRoundRect(cx - 30, topo + 80, 60, 14, 3, tinta);

    escreverCentrado(cv, "VENCEU!", topo + 112, 4, tinta);
    char linha[48];
    snprintf(linha, sizeof(linha), "partida: %s", formatTurno(partidaS).c_str());
    escreverCentrado(cv, linha, topo + 162, 2, tinta);
    if (desdeAnteriorS < 0)
        snprintf(linha, sizeof(linha), "primeira vitoria");
    else
        snprintf(linha, sizeof(linha), "anterior: ha %s",
                 formatTurno(desdeAnteriorS).c_str());
    escreverCentrado(cv, linha, topo + 188, 2, tinta);
    display::flush();
}

void novaPartida(uint32_t now) {
    const int w = display::telaW(), h = display::telaH();
    cobrinha::iniciar(jogo, w / CELULA, h / CELULA, esp_random());
    inicioPartidaMs = now;
    premioDesdeMs   = 0;
    perdeuDesdeMs   = 0;
    desenharCobrinha();
}

void tickCobrinha(uint32_t now) {
    if (perdeuDesdeMs) {
        if ((now - perdeuDesdeMs) >= DERROTA_MS) novaPartida(now);
        return;
    }
    if (premioDesdeMs) {
        if ((now - premioDesdeMs) >= PREMIO_MS) {
            novaPartida(now);
            return;
        }
        if ((now - ultimoMs) < PISCA_MS) return;
        ultimoMs = now;
        desenharPremio(((now - premioDesdeMs) / PISCA_MS) % 2 == 0);
        return;
    }

    if ((now - ultimoMs) < PASSO_COBRA_MS) return;
    ultimoMs = now;
    const cobrinha::Resultado r = cobrinha::passo(jogo);
    // Perdeu: a batida fica na tela e espera. Venceu: a grade cheia, um
    // instante antes do premio.
    if (r == cobrinha::Resultado::Perdeu) perdeuDesdeMs = now ? now : 1;
    if (r == cobrinha::Resultado::Venceu) {
        partidaS       = (int)((now - inicioPartidaMs) / 1000);
        desdeAnteriorS = ultimaVitoriaMs ? (int)((now - ultimaVitoriaMs) / 1000) : -1;
        ultimaVitoriaMs = now;
        premioDesdeMs   = now ? now : 1;
    }
    desenharCobrinha();
}

// ---- O aquario ----

const uint16_t CORES_PEIXE[aquario::CORES] = {
    RGB565(255, 140, 30), RGB565(250, 215, 50), RGB565(60, 220, 230),
    RGB565(250, 110, 170), RGB565(150, 120, 255),
};

void pintarFundo() {
    Arduino_Canvas *cv = display::canvas();
    const int w = cena.w, h = cena.h;
    // A agua clareia para cima, onde a luz entra.
    for (int y = 0; y < cena.areia; y++) {
        const int f = (y * 255) / cena.areia;
        cv->drawFastHLine(0, y, w, RGB565(20 - f * 15 / 255, 110 - f * 70 / 255,
                                          170 - f * 80 / 255));
    }
    cv->fillRect(0, cena.areia, w, h - cena.areia, RGB565(200, 170, 110));
    // Pedrinhas na areia e duas pedras grandes, no mesmo lugar sempre.
    randomSeed(7);
    for (int i = 0; i < w / 6; i++)
        cv->fillCircle(random(w), cena.areia + 3 + random(h - cena.areia - 4),
                       1 + random(2), RGB565(150 + random(60), 125 + random(40), 80));
    cv->fillEllipse(w * 22 / 100, cena.areia + 2, 26, 16, RGB565(90, 90, 100));
    cv->fillEllipse(w * 78 / 100, cena.areia + 2, 20, 12, RGB565(110, 105, 115));
    randomSeed(esp_random());

    free(fundo);
    fundo = (uint16_t *)ps_malloc(display::quadroBytes());
    if (fundo) display::copiarQuadro((uint8_t *)fundo, display::quadroBytes());
}

void desenharAquario() {
    Arduino_Canvas *cv = display::canvas();
    if (fundo) memcpy(cv->getFramebuffer(), fundo, display::quadroBytes());

    // As algas balancam: quanto mais alto o gomo, mais ele vai de lado.
    const int algas[] = {8, 35, 55, 92};
    for (int a = 0; a < 4; a++) {
        const int x0 = cena.w * algas[a] / 100;
        const int gomos = 9 + a * 2;
        for (int k = 0; k < gomos; k++) {
            const float desvio = sinf(cena.t * 1.4f + k * 0.45f + a) * k * 0.9f;
            cv->fillCircle(x0 + (int)desvio, cena.areia - k * 8, 5 - k / 5,
                           RGB565(30, 150 + (k * 5) % 60, 70));
        }
    }

    for (const aquario::Bolha &b : cena.bolhas) {
        cv->drawCircle((int)b.x, (int)b.y, b.r, RGB565(190, 230, 255));
        cv->drawPixel((int)b.x - 1, (int)b.y - 1, RGB565(255, 255, 255));
    }

    for (const aquario::Peixe &p : cena.peixes) {
        const int x = (int)p.x, y = (int)p.y, t = p.tam;
        const int d = p.vx >= 0 ? 1 : -1;     // para onde ele olha
        const uint16_t cor = CORES_PEIXE[p.cor];
        cv->fillTriangle(x - d * (t - 2), y, x - d * (t + t * 7 / 10), y - t * 6 / 10,
                         x - d * (t + t * 7 / 10), y + t * 6 / 10, cor);
        cv->fillEllipse(x, y, t, t * 6 / 10, cor);
        cv->fillCircle(x + d * t / 2, y - t / 6, t / 5 + 1, RGB565(255, 255, 255));
        cv->drawPixel(x + d * (t / 2 + 1), y - t / 6, RGB565(0, 0, 0));
    }
    display::flush();
}

}  // namespace

void abrir(int qual) {
    fechar();
    aberta   = qual;
    ultimoMs = millis();
    const int w = display::telaW(), h = display::telaH();
    switch (qual) {
        case COBRINHA:
            novaPartida(ultimoMs);
            break;
        case AQUARIO:
            aquario::iniciar(cena, w, h, esp_random());
            pintarFundo();
            desenharAquario();
            break;
        default:
            abrirFoto();
            break;
    }
}

void tick(uint32_t now, bool dedoNaTela) {
    if (dedoNaTela) ultimoDedo = now;
    if (ultimoDedo && (now - ultimoDedo) < 600) return;

    if (aberta == COBRINHA) {
        tickCobrinha(now);
    } else if (aberta == AQUARIO && (now - ultimoMs) >= QUADRO_AQUA_MS) {
        // Depois de uma pausa (o dedo), o peixe nao salta: no maximo 0,1 s.
        const float dt = fminf((now - ultimoMs) / 1000.0f, 0.1f);
        ultimoMs = now;
        aquario::avancar(cena, dt);
        desenharAquario();
    }
}

void fechar() {
    aberta = -1;
    free(fundo);
    fundo = nullptr;
}

}  // namespace descanso
