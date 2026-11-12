#pragma once
#include <stdint.h>
#include <vector>

// O AQUARIO, sem o Arduino: onde cada peixe e cada bolha esta a cada instante.
// Quem desenha e src/descanso.cpp.
namespace aquario {

struct Peixe {
    float x = 0, y = 0;
    float vx = 0;        // px/s; o sinal e para onde ele olha
    float base = 0;      // a altura em torno da qual ele ondula
    float fase = 0;
    int   tam = 10;      // o raio do corpo
    int   cor = 0;       // indice da paleta de quem desenha
};

struct Bolha {
    float x = 0, y = 0;
    float vy = 0;        // px/s, para cima
    int   r = 2;
};

struct Cena {
    int w = 0, h = 0;
    int areia = 0;       // y onde a areia comeca
    float t = 0;         // segundos desde o inicio
    std::vector<Peixe> peixes;
    std::vector<Bolha> bolhas;
    uint32_t sorte = 1;
};

const int PEIXES = 7;
const int BOLHAS = 14;
const int CORES  = 5;

void iniciar(Cena &c, int w, int h, uint32_t semente);

// Avanca `dt` segundos: o peixe nada de lado, ondula e vira na parede; a bolha
// sobe e, saindo pela superficie, renasce na areia.
void avancar(Cena &c, float dt);
}
