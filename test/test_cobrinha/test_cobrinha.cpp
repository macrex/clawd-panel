#include <unity.h>
#include <stdio.h>
#include <stdlib.h>
#include "cobrinha.h"

using namespace cobrinha;

static bool noCorpo(const Jogo &j, Ponto p) {
    for (const Ponto &c : j.corpo)
        if (c.x == p.x && c.y == p.y) return true;
    return false;
}

// O circuito passa por todas as casas uma vez, e casas vizinhas no circuito
// (inclusive a ultima com a primeira) sao vizinhas na grade.
static void conferirCircuito(const Jogo &j) {
    const int n = j.w * j.h;
    std::vector<Ponto> porOrdem(n, Ponto{-1, -1});
    for (int i = 0; i < n; i++) {
        TEST_ASSERT_EQUAL(-1, porOrdem[j.ordem[i]].x);   // posicao unica
        porOrdem[j.ordem[i]] = {i % j.w, i / j.w};
    }
    for (int k = 0; k < n; k++) {
        const Ponto a = porOrdem[k], b = porOrdem[(k + 1) % n];
        TEST_ASSERT_EQUAL(1, abs(a.x - b.x) + abs(a.y - b.y));
    }
}

// Joga ate o fim, conferindo a cada passo: dentro da grade, sem se cruzar, de
// casa vizinha em casa vizinha.
static Resultado jogar(Jogo &j) {
    const int n = j.w * j.h;
    Resultado r = Resultado::Andou;
    while (r != Resultado::Venceu && r != Resultado::Perdeu) {
        const Ponto antes = j.corpo[0];
        r = passo(j);
        if (r == Resultado::Perdeu) break;
        const Ponto c = j.corpo[0];
        TEST_ASSERT_EQUAL(1, abs(c.x - antes.x) + abs(c.y - antes.y));
        std::vector<uint8_t> ocupada(n, 0);
        for (const Ponto &p : j.corpo) {
            TEST_ASSERT_TRUE(p.x >= 0 && p.x < j.w && p.y >= 0 && p.y < j.h);
            TEST_ASSERT_EQUAL(0, ocupada[p.y * j.w + p.x]);
            ocupada[p.y * j.w + p.x] = 1;
        }
    }
    return r;
}

void test_o_circuito_e_valido_e_muda_a_cada_partida(void) {
    const int grades[3][2] = {{20, 30}, {30, 20}, {4, 4}};
    for (const auto &g : grades) {
        Jogo a, b;
        iniciar(a, g[0], g[1], 11);
        iniciar(b, g[0], g[1], 12);
        conferirCircuito(a);
        conferirCircuito(b);
        if (g[0] > 4) TEST_ASSERT_FALSE(a.ordem == b.ordem);   // outro labirinto
    }
}

void test_nasce_com_tres_e_comida_fora_do_corpo(void) {
    Jogo j;
    iniciar(j, 20, 30, 42);
    TEST_ASSERT_EQUAL(3, (int)j.corpo.size());
    TEST_ASSERT_FALSE(noCorpo(j, j.comida));
}

void test_comer_cresce(void) {
    Jogo j;
    iniciar(j, 20, 30, 42, 0);
    // A comida na proxima casa do circuito: a cabeca vai nela de qualquer jeito.
    const int cab = j.ordem[j.corpo[0].y * 20 + j.corpo[0].x];
    for (int i = 0; i < 20 * 30; i++)
        if (j.ordem[i] == (cab + 1) % 600) j.comida = {i % 20, i / 20};
    TEST_ASSERT_EQUAL(Resultado::Comeu, passo(j));
    TEST_ASSERT_EQUAL(4, (int)j.corpo.size());
    TEST_ASSERT_FALSE(noCorpo(j, j.comida));
}

// Sem descuido, a regra vence sempre, enchendo a grade.
void test_sem_descuido_vence_sempre(void) {
    const int grades[2][2] = {{20, 30}, {30, 20}};
    for (const auto &g : grades) {
        for (uint32_t semente = 1; semente <= 3; semente++) {
            Jogo j;
            iniciar(j, g[0], g[1], semente * 7919, 0);
            TEST_ASSERT_EQUAL(Resultado::Venceu, jogar(j));
            TEST_ASSERT_EQUAL(j.w * j.h, (int)j.corpo.size());
        }
    }
}

// Com o descuido da placa ela ganha a maioria e perde algumas — nunca tudo
// igual. 30 partidas com sementes fixas; a taxa medida em 60 foi ~70%.
void test_com_descuido_ganha_e_perde(void) {
    int vitorias = 0;
    const int jogos = 30;
    for (int g = 0; g < jogos; g++) {
        Jogo j;
        iniciar(j, g % 2 ? 20 : 30, g % 2 ? 30 : 20, 1000 + g * 7919);
        if (jogar(j) == Resultado::Venceu) vitorias++;
    }
    printf("com descuido: %d/%d vitorias\n", vitorias, jogos);
    TEST_ASSERT_TRUE(vitorias >= jogos * 4 / 10);
    TEST_ASSERT_TRUE(vitorias <= jogos * 9 / 10);
}

void setUp(void) {}
void tearDown(void) {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_o_circuito_e_valido_e_muda_a_cada_partida);
    RUN_TEST(test_nasce_com_tres_e_comida_fora_do_corpo);
    RUN_TEST(test_comer_cresce);
    RUN_TEST(test_sem_descuido_vence_sempre);
    RUN_TEST(test_com_descuido_ganha_e_perde);
    return UNITY_END();
}
