#include <unity.h>
#include "aquario.h"

using namespace aquario;

// Dez minutos a 15 quadros por segundo, nas duas orientacoes: peixe nenhum sai
// da agua e bolha nenhuma some de vez.
void test_peixes_e_bolhas_ficam_na_agua(void) {
    const int telas[2][2] = {{320, 480}, {480, 320}};
    for (const auto &t : telas) {
        Cena c;
        iniciar(c, t[0], t[1], 3);
        TEST_ASSERT_EQUAL(PEIXES, (int)c.peixes.size());
        TEST_ASSERT_EQUAL(BOLHAS, (int)c.bolhas.size());
        for (int n = 0; n < 15 * 600; n++) {
            avancar(c, 1.0f / 15);
            for (const Peixe &p : c.peixes) {
                TEST_ASSERT_TRUE(p.x - p.tam >= 0 && p.x + p.tam <= c.w);
                TEST_ASSERT_TRUE(p.y - p.tam >= 0 && p.y + p.tam <= c.areia);
            }
            for (const Bolha &b : c.bolhas)
                TEST_ASSERT_TRUE(b.y >= -b.r && b.y <= c.areia);
        }
    }
}

void test_o_peixe_vira_na_parede(void) {
    Cena c;
    iniciar(c, 320, 480, 3);
    Peixe &p = c.peixes[0];
    p.x = 300;
    p.vx = 40;
    avancar(c, 1.0f);
    TEST_ASSERT_TRUE(p.vx < 0);
}

void test_a_bolha_que_sai_renasce_na_areia(void) {
    Cena c;
    iniciar(c, 320, 480, 3);
    Bolha &b = c.bolhas[0];
    b.y = 0;
    b.vy = 50;
    avancar(c, 0.5f);
    TEST_ASSERT_EQUAL_FLOAT((float)c.areia, b.y);
}

void setUp(void) {}
void tearDown(void) {}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_peixes_e_bolhas_ficam_na_agua);
    RUN_TEST(test_o_peixe_vira_na_parede);
    RUN_TEST(test_a_bolha_que_sai_renasce_na_areia);
    return UNITY_END();
}
