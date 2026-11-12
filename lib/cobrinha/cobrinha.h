#pragma once
#include <stdint.h>
#include <vector>

// A COBRINHA que joga sozinha, sem o Arduino: a grade, a regra e a cabeca que
// escolhe o caminho. Quem desenha e src/descanso.cpp.
//
// A cabeca segue um circuito que passa por todas as casas (um ciclo
// hamiltoniano) e corta caminho quando o atalho nao a tranca. O circuito e
// SORTEADO a cada partida — o contorno de uma arvore aleatoria, um labirinto
// diferente toda vez —, e a comida cai ao acaso: nenhuma partida repete outra.
//
// Seguindo a regra ela sempre vence. O que a faz perder e o DESCUIDO: de vez em
// quando ela corre direto para a comida sem respeitar o circuito, e isso pode
// (ou nao) tranca-la mais adiante.
namespace cobrinha {

struct Ponto {
    int x = 0, y = 0;
};

struct Jogo {
    int w = 0, h = 0;              // a grade, em celulas; `w` e `h` pares
    std::vector<Ponto> corpo;      // corpo[0] e a cabeca
    Ponto comida;
    int dx = 1, dy = 0;            // a direcao do ultimo passo
    int fome = 0;                  // passos desde a ultima comida
    std::vector<int> ordem;        // a posicao de cada casa (y*w+x) no circuito
    uint32_t sorte = 1;            // xorshift: a mesma semente da o mesmo jogo
    int descuidoPorMilhao = 0;     // a chance de cada passo ser um descuido
};

enum class Resultado { Andou, Comeu, Venceu, Perdeu };

// A chance de descuido da placa, por milhao de passos. Medida no PC (60
// partidas, 20x30 e 30x20): 200 vence ~70%, 300 ~52%, 1000 ~13%. Uma partida
// vencedora leva ~31 min na placa; a perdida, menos.
const int DESCUIDO_POR_MILHAO = 200;

void iniciar(Jogo &j, int w, int h, uint32_t semente,
             int descuidoPorMilhao = DESCUIDO_POR_MILHAO);

// Um passo. Venceu = a grade encheu; Perdeu = ficou sem saida. Nos dois casos
// quem chama decide quando recomecar.
Resultado passo(Jogo &j);
}
