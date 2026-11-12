#pragma once
#include <stdint.h>

// As TELAS DE DESCANSO do quadro: a foto do cartao, a cobrinha que joga
// sozinha e o aquario. Nenhuma pede toque — sao para olhar. A regra de cada uma
// mora em lib/ (cobrinha, aquario); aqui fica so o desenho.
namespace descanso {

enum { FOTO, COBRINHA, AQUARIO, TELAS };

// Desenha o primeiro quadro da tela `qual` (0..TELAS-1), na orientacao atual.
void abrir(int qual);

// Anima a tela aberta. Chame a cada volta do laco; ela mesma limita o ritmo, e
// congela enquanto ha dedo na tela — cada quadro e um flush inteiro (~64 ms),
// e o gesto que fecha nao pode se perder dentro dele.
void tick(uint32_t now, bool dedoNaTela);

// Solta a PSRAM da tela aberta.
void fechar();
}
