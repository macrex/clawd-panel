#include <unity.h>
#include "layout.h"

// Os alvos de toque conferidos contra uma FOTO da tela real.
//
// A placa mandou o quadro pelo `POST /tela` em 17/08/2026, em pe, 320x480 — o
// mesmo protocolo do `tools/tela.py`. As coordenadas abaixo foram MEDIDAS nessa
// imagem, sobre os elementos desenhados, e sao a unica coisa neste arquivo que
// nao veio do codigo.
//
// E isso que o teste prova: que o retangulo que RESPONDE ao dedo cobre o
// desenho que CONVIDA o dedo. Um alvo errado nao da erro — ele so nao responde,
// ou responde no lugar do vizinho, e a unica forma de descobrir e tocando.
//
// O que a foto mostrava, e onde:
//
// AS MEDIDAS FORAM REFEITAS em 21/08/2026, sobre uma foto nova: os limites
// deixaram de ser duas faixas empilhadas de 70 px e viraram duas COLUNAS de
// 143x98 lado a lado, e as coordenadas antigas apontavam para o vazio abaixo
// delas. O teste seguiu a tela — nao o contrario.
//
// O que a foto de 21/08 mostrava, e onde:
//
//   fogo do nivel (canto superior esquerdo)   x 8..48    y 5..45
//   turma do South Park                       x 34..283  y 52..100
//   coluna SESSAO, rotulo a esquerda          x 23..77   y 126..135
//   coluna SESSAO, "20%" a direita            x 93..150  y 140..159
//   coluna SEMANA, rotulo a esquerda          x 172..229 y 126..135
//   coluna SEMANA, "81%" a direita            x 242..299 y 140..159
//   coluna SESSAO, barra                      x 22..148  y 170..177
//   coluna SESSAO, prazo (rodape)             x 23..51   y 190..199

void setUp(void) {}
void tearDown(void) {}

// O bicho do cabecalho e a unica saida da tela em pe — se ele nao responder, nao
// ha como voltar para a paisagem sem reiniciar a placa.
void test_o_icone_do_cabecalho_cobre_o_fogo_desenhado(void) {
    const Alvo a = alvoIconeCabecalho();
    TEST_ASSERT_TRUE(dentro(a, 8, 5));      // canto do desenho
    TEST_ASSERT_TRUE(dentro(a, 48, 45));    // canto oposto
    TEST_ASSERT_TRUE(dentro(a, 28, 25));    // meio, onde o dedo cai

    // E ele nao invade a turma, que comeca em y=55 e mora logo abaixo.
    TEST_ASSERT_FALSE(dentro(a, 28, 55));
    TEST_ASSERT_FALSE(dentro(a, 28, 80));
}

// Na tela nova aquele canto e o NOME, que vai de x=14 a x=176 em corpo 3. O
// alvo cobre a palavra INTEIRA: o giro e a unica saida do modo em pe, e um
// controle sem saida alternativa nao pode responder so na primeira metade.
void test_o_alvo_do_cabecalho_cobre_o_nome_inteiro(void) {
    const Alvo a = alvoIconeCabecalho();
    TEST_ASSERT_TRUE(dentro(a, 14, 20));     // primeira letra
    TEST_ASSERT_TRUE(dentro(a, 176, 20));    // ultima letra
    TEST_ASSERT_TRUE(dentro(a, 95, 20));     // meio da palavra

    // E para antes da HORA, que comeca em 186 e nao e alvo de nada.
    TEST_ASSERT_FALSE(dentro(a, 186, 20));
}

void test_o_alvo_da_sessao_cobre_o_percentual_desenhado(void) {
    const Alvo a = alvoPctSessao();
    TEST_ASSERT_TRUE(dentro(a, 93, 140));    // canto do "20%"
    TEST_ASSERT_TRUE(dentro(a, 150, 159));   // canto oposto
    TEST_ASSERT_TRUE(dentro(a, 121, 149));   // meio, onde o dedo cai
}

void test_o_alvo_da_semana_cobre_o_percentual_desenhado(void) {
    const Alvo a = alvoPctSemana();
    TEST_ASSERT_TRUE(dentro(a, 242, 140));
    TEST_ASSERT_TRUE(dentro(a, 299, 159));
    TEST_ASSERT_TRUE(dentro(a, 270, 149));   // meio do "81%"
}

// A metade ESQUERDA da coluna da semana e onde o rotulo esta escrito, e ela
// nao responde a nada. Ja respondeu — ensaiava a morte do Kenny —, e o alvo
// saiu junto com aquele estado: um retangulo sem acao ali so roubaria o toque
// de quem erra a mira no percentual ao lado.
void test_o_rotulo_da_semana_nao_dispara_nada(void) {
    const Alvo semana = alvoPctSemana();
    TEST_ASSERT_FALSE(dentro(semana, 172, 126));   // canto do "SEMANA"
    TEST_ASSERT_FALSE(dentro(semana, 229, 135));   // fim da palavra
    TEST_ASSERT_FALSE(dentro(semana, 200, 130));   // meio da palavra
}

// As duas janelas agora sao VIZINHAS DE LADO, e nao mais empilhadas: elas
// dividem a mesma altura e o que as separa e o x. Um toque na coluna de 5h nao
// pode abrir a tela da de 7 dias.
void test_as_duas_colunas_nao_se_pisam(void) {
    const Alvo sessao = alvoPctSessao();
    const Alvo semana = alvoPctSemana();

    TEST_ASSERT_TRUE(sessao.x + sessao.w <= semana.x);
    TEST_ASSERT_FALSE(dentro(sessao, 270, 149));   // o "81%" nao e da sessao
    TEST_ASSERT_FALSE(dentro(semana, 121, 149));   // nem o "20%" e da semana

    // O vao de 6 px entre as colunas nao pertence a ninguem: um dedo ali nao
    // pode disparar o ensaio errado.
    TEST_ASSERT_FALSE(dentro(sessao, 159, 149));
    TEST_ASSERT_FALSE(dentro(semana, 159, 149));
}

// A coluna da SESSAO tem a metade esquerda LIVRE — o rotulo dela nunca teve
// ensaio. Um alvo ali roubaria o toque de quem erra a mira no percentual.
void test_o_rotulo_da_sessao_nao_dispara_nada(void) {
    const Alvo sessao = alvoPctSessao();
    TEST_ASSERT_FALSE(dentro(sessao, 23, 130));    // canto do "SESSAO"
    TEST_ASSERT_FALSE(dentro(sessao, 77, 130));    // fim da palavra
    TEST_ASSERT_FALSE(dentro(alvoPctSemana(), 50, 130));
}

// A altura util cresceu de 40 para 98 px: a coluna inteira responde, do titulo
// ao rodape. Era 40 porque duas faixas empilhadas dividiam a vertical.
void test_o_alvo_cobre_a_coluna_inteira_em_altura(void) {
    const Alvo a = alvoPctSemana();
    TEST_ASSERT_EQUAL_INT(114, a.y);
    TEST_ASSERT_EQUAL_INT(98, a.h);
    TEST_ASSERT_TRUE(dentro(a, 270, 177));   // a altura da barra
    TEST_ASSERT_TRUE(dentro(a, 270, 199));   // a altura do rodape
    TEST_ASSERT_FALSE(dentro(a, 270, 212));  // e para onde a coluna acaba
}

// Os alvos ficam DENTRO da tela. Um retangulo que passa da borda responde a
// toques que o painel nem reporta, e some do lado de fora sem ninguem notar.
void test_nenhum_alvo_escapa_da_tela(void) {
    const Alvo todos[] = {alvoIconeCabecalho(), alvoPctSessao(),
                          alvoPctSemana()};
    for (const Alvo &a : todos) {
        TEST_ASSERT_TRUE(a.x >= 0 && a.y >= 0);
        TEST_ASSERT_TRUE(a.w > 0 && a.h > 0);
        TEST_ASSERT_TRUE(a.x + a.w <= 320);
        TEST_ASSERT_TRUE(a.y + a.h <= 480);
    }
}

// A margem do card e simetrica: o alvo da direita tem que terminar onde o card
// termina, senao o percentual desenhado na borda fica fora do que responde.
void test_o_alvo_da_direita_termina_no_fim_do_card(void) {
    const Alvo a = alvoPctSemana();
    TEST_ASSERT_EQUAL_INT(320 - 14, a.x + a.w);
}


// ---- As ruas dos agentes ----
// O mesmo desenho responde ao dedo (em pe) e e pintado: a geometria e uma so.

static void confereAlvo(const Alvo &a, int x, int y, int w, int h) {
    TEST_ASSERT_EQUAL_INT(x, a.x);
    TEST_ASSERT_EQUAL_INT(y, a.y);
    TEST_ASSERT_EQUAL_INT(w, a.w);
    TEST_ASSERT_EQUAL_INT(h, a.h);
}

// As medidas do desenho aprovado em 01/01/2027.
void test_ruas_deitadas(void) {
    const RuasGeo g = ruasDosAgentes(4, false);
    TEST_ASSERT_EQUAL_INT(1, (int)g.ruas.size());
    TEST_ASSERT_EQUAL_INT(1, g.esc);
    confereAlvo(g.ruas[0], 14, 203, 452, 64);
    confereAlvo(g.lotes[0], 14, 203, 113, 64);
    confereAlvo(g.lotes[3], 353, 203, 113, 64);
    // Um agente so nao ganha a rua inteira: a placa dele teria 444 px.
    TEST_ASSERT_EQUAL_INT(150, ruasDosAgentes(1, false).lotes[0].w);
    // Doze lado a lado: ninguem que dorme fica atras de um "+N".
    TEST_ASSERT_EQUAL_INT(1, (int)ruasDosAgentes(12, false).ruas.size());
}

void test_ruas_em_pe(void) {
    RuasGeo g = ruasDosAgentes(3, true);
    TEST_ASSERT_EQUAL_INT(2, (int)g.ruas.size());
    TEST_ASSERT_EQUAL_INT(2, g.esc);
    confereAlvo(g.lotes[1], 160, 228, 146, 110);
    confereAlvo(g.lotes[2], 14, 346, 146, 110);
    g = ruasDosAgentes(5, true);                       // enche a altura em tres ruas
    TEST_ASSERT_EQUAL_INT(1, g.esc);
    confereAlvo(g.lotes[4], 14, 384, 146, 72);
    g = ruasDosAgentes(8, true);
    TEST_ASSERT_EQUAL_INT(3, (int)g.ruas.size());
    TEST_ASSERT_EQUAL_INT(1, g.esc);
    confereAlvo(g.lotes[7], 111, 384, 97, 72);
    g = ruasDosAgentes(12, true);
    TEST_ASSERT_EQUAL_INT(3, (int)g.ruas.size());
    confereAlvo(g.lotes[11], 233, 384, 73, 72);
}

// Nada sai da area das sessoes, todo lote esta dentro de uma rua e nenhum pisa no
// vizinho — um alvo por cima do outro abriria o terminal do agente errado.
void test_lotes_nao_se_sobrepoem_nem_saem_da_rua(void) {
    for (bool emPe : {false, true}) {
        TEST_ASSERT_TRUE(ruasDosAgentes(0, emPe).lotes.empty());
        for (int n = 1; n <= 16; n++) {
            const RuasGeo g = ruasDosAgentes(n, emPe);
            const auto &v = g.lotes;
            TEST_ASSERT_EQUAL_INT(n < LOTES_MAX ? n : LOTES_MAX, (int)v.size());
            for (const Alvo &r : g.ruas)
                TEST_ASSERT_TRUE(r.x == 14 && r.x + r.w == (emPe ? 306 : 466) &&
                                 r.y >= (emPe ? 228 : 203) &&
                                 r.y + r.h <= (emPe ? 456 : 267));
            for (size_t i = 0; i < v.size(); i++) {
                const Alvo &a = v[i];
                // O bicho e o poste cabem no lote, e o bicho embaixo do poste.
                TEST_ASSERT_TRUE(a.w >= 32 * g.esc + 5);
                TEST_ASSERT_TRUE(a.h - peDoLote(a.w) >= 22 * g.esc + 6);
                bool dentroDeUma = false;
                for (const Alvo &r : g.ruas)
                    dentroDeUma |= a.y == r.y && a.h == r.h && a.x >= r.x &&
                                   a.x + a.w <= r.x + r.w;
                TEST_ASSERT_TRUE(dentroDeUma);
                for (size_t j = 0; j < i; j++)
                    TEST_ASSERT_TRUE(a.x >= v[j].x + v[j].w || v[j].x >= a.x + a.w ||
                                     a.y >= v[j].y + v[j].h || v[j].y >= a.y + a.h);
            }
        }
    }
}

// ---- Os temas de tela propria ----
void test_os_lugares_cabem_na_tela_e_nao_se_sobrepoem(void) {
    for (bool emPe : {false, true}) {
        TEST_ASSERT_TRUE(lugaresDosAgentes(0, emPe).empty());
        for (int n = 1; n <= 12; n++) {
            const std::vector<Alvo> v = lugaresDosAgentes(n, emPe);
            TEST_ASSERT_EQUAL_INT(n < LUGARES_MAX ? n : LUGARES_MAX, (int)v.size());
            for (size_t i = 0; i < v.size(); i++) {
                const Alvo &a = v[i];
                TEST_ASSERT_TRUE(a.x >= 14 && a.x + a.w <= (emPe ? 306 : 466));
                TEST_ASSERT_TRUE(a.y + a.h <= (emPe ? 462 : 304));
                TEST_ASSERT_TRUE(a.w >= (emPe ? 70 : 56));     // em pe o bicho e em dobro
                for (size_t j = 0; j < i; j++)
                    TEST_ASSERT_TRUE(a.x >= v[j].x + v[j].w || a.y >= v[j].y + v[j].h);
                // O dedo no anel nao pode abrir o terminal de ninguem.
                for (int qual = 0; emPe && qual < 2; qual++)
                    TEST_ASSERT_TRUE(a.y >= alvoAnelProprio(qual).y + alvoAnelProprio(qual).h);
            }
        }
    }
    TEST_ASSERT_TRUE(alvoAnelProprio(0).x + alvoAnelProprio(0).w <= alvoAnelProprio(1).x);
}

// ---- A borda de quem roda ----
// A luz anda pixel a pixel: o caminho tem que ser continuo, fechado, sem repetir
// ponto, e cobrir as pontas de cada linha do lote — senao a borda aparece com
// falha no canto.
void test_a_borda_e_um_caminho_fechado_no_contorno(void) {
    const int casos[][2] = {{150, 64}, {113, 64}, {37, 64}, {146, 110}, {73, 72}};
    for (const auto &t : casos) {
        const int w = t[0], h = t[1], P = perimetro(w, h);
        std::vector<char> visto(w * h, 0);
        int ai, aj;
        pontoDaBorda(P - 1, w, h, ai, aj);
        for (int k = 0; k < P; k++) {
            int i, j;
            pontoDaBorda(k, w, h, i, j);
            TEST_ASSERT_TRUE(i >= 0 && i < w && j >= 0 && j < h);
            TEST_ASSERT_FALSE(visto[j * w + i]);
            visto[j * w + i] = 1;
            TEST_ASSERT_TRUE(abs(i - ai) <= 1 && abs(j - aj) <= 1);
            ai = i; aj = j;
        }
        for (int j = 0; j < h; j++) {
            TEST_ASSERT_TRUE(visto[j * w + recuoDaBorda(j, h)]);
            TEST_ASSERT_TRUE(visto[j * w + w - 1 - recuoDaBorda(j, h)]);
        }
        for (int i = 0; i < w; i++) {
            TEST_ASSERT_TRUE(visto[recuoDaBorda(i, w) * w + i]);
            TEST_ASSERT_TRUE(visto[(h - 1 - recuoDaBorda(i, w)) * w + i]);
        }
    }
}

// No sentido do relogio, a partir do canto de cima a esquerda.
void test_a_borda_anda_no_sentido_do_relogio(void) {
    int i, j;
    pontoDaBorda(0, 192, 56, i, j);
    TEST_ASSERT_TRUE(i < 8 && j < 8);
    pontoDaBorda(50, 192, 56, i, j);
    TEST_ASSERT_EQUAL_INT(0, j);
    TEST_ASSERT_TRUE(i > 8);
    pontoDaBorda(perimetro(192, 56) - 20, 192, 56, i, j);
    TEST_ASSERT_EQUAL_INT(0, i);                       // a volta fecha subindo
}

// ---- Os dois aneis da primeira tela DEITADA ----
// Medidas do desenho (drawDeitadaNova, com L_MARG 14, L_ANEL_R1 68, vao 10 e
// coluna de texto de 76): cada grupo centrado na sua metade de 226 px poe os
// centros em x=84 e x=310, na linha y=118. O rotulo da janela ("SESSAO",
// "SEMANA") fica no miolo, 15 px abaixo do centro.
void test_os_aneis_deitados_cobrem_o_rotulo_do_miolo(void) {
    const Alvo ses = alvoAnelSessaoDeitado();
    const Alvo sem = alvoAnelSemanaDeitado();

    TEST_ASSERT_TRUE(dentro(ses, 84, 133));      // onde "SESSAO" esta escrito
    TEST_ASSERT_TRUE(dentro(sem, 310, 133));     // e "SEMANA"
    TEST_ASSERT_TRUE(dentro(ses, 84, 118));      // o percentual, logo acima
    TEST_ASSERT_TRUE(dentro(sem, 310, 118));
}

// Um anel nao responde pelo outro: sao duas telas diferentes que eles abrem.
void test_os_dois_aneis_deitados_nao_se_pisam(void) {
    TEST_ASSERT_FALSE(dentro(alvoAnelSessaoDeitado(), 310, 133));
    TEST_ASSERT_FALSE(dentro(alvoAnelSemanaDeitado(), 84, 133));
    // E o vao entre eles nao pertence a ninguem.
    TEST_ASSERT_FALSE(dentro(alvoAnelSessaoDeitado(), 200, 118));
    TEST_ASSERT_FALSE(dentro(alvoAnelSemanaDeitado(), 200, 118));
}

// Eles ficam INTEIROS abaixo do cabecalho (linha em y=42) e dentro da tela
// deitada: um alvo que subisse ali roubaria o toque do botao de girar, que e a
// unica saida da orientacao.
void test_os_aneis_deitados_nao_invadem_o_cabecalho_nem_a_borda(void) {
    const Alvo a[2] = {alvoAnelSessaoDeitado(), alvoAnelSemanaDeitado()};
    for (int i = 0; i < 2; i++) {
        TEST_ASSERT_TRUE(a[i].y > 46);                  // abaixo do alvo do giro
        TEST_ASSERT_TRUE(a[i].x >= 0);
        TEST_ASSERT_TRUE(a[i].x + a[i].w <= 480);       // dentro da tela deitada
        TEST_ASSERT_TRUE(a[i].y + a[i].h <= 320);
    }
}

// A escala dos bichos deitados, contra a caixa REAL da tela (240x250) e os
// tamanhos REAIS dos dois sprites, lidos dos arquivos: o Token e 224x336 e o
// Clawd dormindo e 192x169.
void test_a_escala_enche_a_caixa_sem_estourar(void) {
    // O Token e limitado pela ALTURA: 336 -> 250, e a largura acompanha.
    const Escala t = escalaParaCaber(224, 336, 240, 250);
    TEST_ASSERT_EQUAL_INT(250, 336 * t.num / t.den);
    TEST_ASSERT_EQUAL_INT(166, 224 * t.num / t.den);
    TEST_ASSERT_TRUE(224 * t.num / t.den <= 240);

    // O Clawd dormindo e o contrario: sobra altura, e quem aperta e a LARGURA.
    // Ele CRESCE — por divisor inteiro ficaria parado nos 169 px nativos.
    const Escala o = escalaParaCaber(192, 169, 240, 250);
    TEST_ASSERT_EQUAL_INT(240, 192 * o.num / o.den);
    TEST_ASSERT_EQUAL_INT(211, 169 * o.num / o.den);
    TEST_ASSERT_TRUE(169 * o.num / o.den <= 250);
}

// Cabe exatamente = 1:1, e caixa degenerada nao vira divisao por zero nem
// escala zero — sem escala calculada, o tamanho nativo e a resposta certa.
void test_escala_nos_extremos(void) {
    const Escala igual = escalaParaCaber(240, 250, 240, 250);
    TEST_ASSERT_EQUAL_INT(240, 240 * igual.num / igual.den);
    TEST_ASSERT_EQUAL_INT(250, 250 * igual.num / igual.den);

    const Escala d[4] = {escalaParaCaber(0, 100, 240, 250),
                         escalaParaCaber(100, 0, 240, 250),
                         escalaParaCaber(100, 100, 0, 250),
                         escalaParaCaber(100, 100, 240, -3)};
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(1, d[i].num);
        TEST_ASSERT_EQUAL_INT(1, d[i].den);
    }
}

// As linhas da fila deitada: 34 px de linha, 3 de vao, quatro no maximo.
void test_linhas_da_fila(void) {
    TEST_ASSERT_EQUAL_INT(0, linhaFilaAt(118, 3));      // topo da primeira
    TEST_ASSERT_EQUAL_INT(0, linhaFilaAt(151, 3));      // ultima linha dela
    TEST_ASSERT_EQUAL_INT(-1, linhaFilaAt(152, 3));     // o vao
    TEST_ASSERT_EQUAL_INT(1, linhaFilaAt(155, 3));      // topo da segunda
    TEST_ASSERT_EQUAL_INT(-1, linhaFilaAt(229, 2));     // abaixo da ultima que existe
    TEST_ASSERT_EQUAL_INT(3, linhaFilaAt(229, 9));      // a quarta
    TEST_ASSERT_EQUAL_INT(-1, linhaFilaAt(266, 9));     // a quinta nao e desenhada
    TEST_ASSERT_EQUAL_INT(-1, linhaFilaAt(117, 3));     // acima, nos limites
    TEST_ASSERT_EQUAL_INT(-1, linhaFilaAt(130, 0));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_os_aneis_deitados_cobrem_o_rotulo_do_miolo);
    RUN_TEST(test_os_dois_aneis_deitados_nao_se_pisam);
    RUN_TEST(test_os_aneis_deitados_nao_invadem_o_cabecalho_nem_a_borda);
    RUN_TEST(test_a_escala_enche_a_caixa_sem_estourar);
    RUN_TEST(test_escala_nos_extremos);
    RUN_TEST(test_o_icone_do_cabecalho_cobre_o_fogo_desenhado);
    RUN_TEST(test_o_alvo_do_cabecalho_cobre_o_nome_inteiro);
    RUN_TEST(test_o_alvo_da_sessao_cobre_o_percentual_desenhado);
    RUN_TEST(test_o_alvo_da_semana_cobre_o_percentual_desenhado);
    RUN_TEST(test_o_rotulo_da_semana_nao_dispara_nada);
    RUN_TEST(test_as_duas_colunas_nao_se_pisam);
    RUN_TEST(test_o_rotulo_da_sessao_nao_dispara_nada);
    RUN_TEST(test_o_alvo_cobre_a_coluna_inteira_em_altura);
    RUN_TEST(test_nenhum_alvo_escapa_da_tela);
    RUN_TEST(test_o_alvo_da_direita_termina_no_fim_do_card);
    RUN_TEST(test_ruas_deitadas);
    RUN_TEST(test_ruas_em_pe);
    RUN_TEST(test_lotes_nao_se_sobrepoem_nem_saem_da_rua);
    RUN_TEST(test_os_lugares_cabem_na_tela_e_nao_se_sobrepoem);
    RUN_TEST(test_a_borda_e_um_caminho_fechado_no_contorno);
    RUN_TEST(test_a_borda_anda_no_sentido_do_relogio);
    RUN_TEST(test_linhas_da_fila);
    return UNITY_END();
}
