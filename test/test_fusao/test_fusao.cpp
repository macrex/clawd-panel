#include <unity.h>
#include "fusao.h"

void setUp(void) {}
void tearDown(void) {}

static Agent ag(const char *id, AgentState st, int ctx) {
    Agent a;
    a.id = id;
    a.state = st;
    a.hasContext = ctx >= 0;
    a.contextPct = ctx >= 0 ? ctx : 0;
    return a;
}

void test_fusao_concatena_e_carimba_origem(void) {
    Status base, pc2;
    base.agents.push_back(ag("m1", AgentState::Working, 62));
    pc2.agents.push_back(ag("s1", AgentState::Working, 30));
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(2, (int)base.agents.size());
    // Working 62 vem antes de Working 30; o local continua 0 e o do PC2 vira 1.
    TEST_ASSERT_EQUAL_STRING("m1", base.agents[0].id.c_str());
    TEST_ASSERT_EQUAL_INT(0, base.agents[0].origem);
    TEST_ASSERT_EQUAL_STRING("s1", base.agents[1].id.c_str());
    TEST_ASSERT_EQUAL_INT(1, base.agents[1].origem);
}

void test_bloqueado_do_pc2_vai_para_o_topo(void) {
    // A origem NAO reordena: a regra global (blocked primeiro) vale para a
    // lista fundida, e um bloqueado remoto passa na frente de um working local.
    Status base, pc2;
    base.agents.push_back(ag("m1", AgentState::Working, 90));
    pc2.agents.push_back(ag("s1", AgentState::Blocked, 10));
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_STRING("s1", base.agents[0].id.c_str());
}

void test_sem_contexto_vai_para_o_fim_do_estado(void) {
    Status base, pc2;
    base.agents.push_back(ag("m1", AgentState::Working, -1));   // nao reporta
    pc2.agents.push_back(ag("s1", AgentState::Working, 5));
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_STRING("s1", base.agents[0].id.c_str());
    TEST_ASSERT_EQUAL_STRING("m1", base.agents[1].id.c_str());
}

void test_bloqueio_do_master_vence(void) {
    Status base, pc2;
    base.bloqueio.known = true;
    base.bloqueio.paneId = "w0:m";
    pc2.bloqueio.known = true;
    pc2.bloqueio.paneId = "w0:s";
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_STRING("w0:m", base.bloqueio.paneId.c_str());
    TEST_ASSERT_EQUAL_INT(0, base.bloqueio.origem);
}

void test_bloqueio_do_pc2_quando_master_nao_tem(void) {
    Status base, pc2;
    pc2.bloqueio.known = true;
    pc2.bloqueio.paneId = "w0:s";
    fundirAgentes(base, pc2);
    TEST_ASSERT_TRUE(base.bloqueio.known);
    TEST_ASSERT_EQUAL_STRING("w0:s", base.bloqueio.paneId.c_str());
    TEST_ASSERT_EQUAL_INT(1, base.bloqueio.origem);
}

void test_marcar_origem_carimba_tudo(void) {
    // Fallback: a resposta inteira veio do PC2 e todo mundo e origem 1.
    Status s;
    s.agents.push_back(ag("a", AgentState::Working, 10));
    s.agents.push_back(ag("b", AgentState::Idle, -1));
    s.bloqueio.known = true;
    marcarOrigem(s, 1);
    TEST_ASSERT_EQUAL_INT(1, s.agents[0].origem);
    TEST_ASSERT_EQUAL_INT(1, s.agents[1].origem);
    TEST_ASSERT_EQUAL_INT(1, s.bloqueio.origem);
}

void test_captura_do_pc2_atravessa_a_fusao(void) {
    // O Status do PC2 e DESCARTADO depois da fusao: campo de topo que ninguem
    // copia morre aqui. Sem esta copia, uma foto pedida na segunda maquina
    // nunca chegaria a placa enquanto o master estivesse saudavel.
    Status base, pc2;
    pc2.captura.known = true;
    pc2.captura.id    = 1785439580;
    fundirAgentes(base, pc2);
    TEST_ASSERT_TRUE(base.captura.known);
    TEST_ASSERT_EQUAL_INT(1, base.captura.origem);
}

void test_captura_do_master_vence(void) {
    // Duas maquinas pedindo na mesma volta: atende-se o master agora, e o PC2
    // no proximo poll — dois segundos depois, dentro do prazo de 30 s do pedido.
    Status base, pc2;
    base.captura.known = true;
    base.captura.id    = 100;
    pc2.captura.known  = true;
    pc2.captura.id     = 200;
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(100, (int)base.captura.id);
    TEST_ASSERT_EQUAL_INT(0, base.captura.origem);
}

void test_marcar_origem_carimba_a_captura(void) {
    // A volta inteira veio do PC2 (o master falhou). A foto tem que voltar para
    // quem a pediu — o master nao a espera.
    Status s;
    s.captura.known = true;
    s.captura.id    = 7;
    marcarOrigem(s, 1);
    TEST_ASSERT_EQUAL_INT(1, s.captura.origem);
}

// Uma metrica como a API a publica: viva (memoria false) ou lembranca.
static Metric met(int pct, bool memoria) {
    Metric m;
    m.pct     = pct;
    m.known   = true;
    m.memoria = memoria;
    return m;
}

void test_limite_lembrado_cede_ao_do_pc2_que_esta_vendo(void) {
    // O ultimo terminal do master fechou: a API dele republica a lembranca e o
    // PC2, na MESMA conta, publica leitura viva. E a viva que vai para o anel.
    Status base, pc2;
    base.session = met(22, true);
    base.week    = met(90, true);
    pc2.session  = met(25, false);
    pc2.week     = met(93, false);
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(25, base.session.pct);
    TEST_ASSERT_EQUAL_INT(93, base.week.pct);
    TEST_ASSERT_FALSE(base.session.memoria);
}

void test_limite_vivo_do_master_continua_mandando(void) {
    Status base, pc2;
    base.session = met(22, false);
    pc2.session  = met(25, false);
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(22, base.session.pct);
}

// 05/12/2026: terminal parado no Windows republicava 2% "vivo" enquanto o Mac,
// em uso, ja lia 24%. Entre duas leituras vivas vence a lida ha menos tempo.
void test_leitura_viva_mais_nova_do_pc2_vence(void) {
    Status base, pc2;
    base.session = met(2, false);
    base.session.lidoAgo = 3 * 3600;
    pc2.session  = met(24, false);
    pc2.session.lidoAgo = 30;
    base.week = met(80, false);
    base.week.lidoAgo = 3 * 3600;
    pc2.week  = met(85, false);
    pc2.week.lidoAgo = 30;
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(24, base.session.pct);
    TEST_ASSERT_EQUAL_INT(85, base.week.pct);
}

void test_leitura_viva_mais_nova_do_master_fica(void) {
    Status base, pc2;
    base.session = met(25, false);
    base.session.lidoAgo = 10;
    pc2.session  = met(2, false);
    pc2.session.lidoAgo = 3 * 3600;
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(25, base.session.pct);
}

void test_sem_idade_o_master_vivo_continua(void) {
    // API antiga de um dos lados: sem idade nao ha como comparar.
    Status base, pc2;
    base.session = met(2, false);
    pc2.session  = met(24, false);
    pc2.session.lidoAgo = 30;
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(2, base.session.pct);
}

void test_lembranca_nao_troca_de_lembranca(void) {
    // Duas fotos velhas da mesma conta: trocar so faria o numero piscar.
    Status base, pc2;
    base.session = met(22, true);
    pc2.session  = met(25, true);
    fundirAgentes(base, pc2);
    TEST_ASSERT_EQUAL_INT(22, base.session.pct);
}

void test_janela_desconhecida_no_master_aceita_a_do_pc2(void) {
    // `known` falso e o outro extremo da mesma regra: nao ha o que preservar.
    Status base, pc2;
    pc2.week = met(93, false);
    fundirAgentes(base, pc2);
    TEST_ASSERT_TRUE(base.week.known);
    TEST_ASSERT_EQUAL_INT(93, base.week.pct);
}

// Uma volta perdida do master nao e o master caido. Trocar a tela inteira
// pelo /status do PC2 nesse soluco apagava os cartoes do master e, com o PC2
// ocioso, acendia a tela de offline (semSessao) com o dado de 6 s.
void test_soluco_do_master_nao_entrega_a_tela_ao_pc2(void) {
    TEST_ASSERT_FALSE(usarReserva(0));
    TEST_ASSERT_FALSE(usarReserva(RESERVA_APOS_MS - 1));
}

void test_master_calado_de_verdade_passa_a_vez_ao_pc2(void) {
    TEST_ASSERT_TRUE(usarReserva(RESERVA_APOS_MS));
    // A reserva tem que assumir ANTES da tela de servidor fora (45 s), senao
    // ela nunca chega a aparecer.
    TEST_ASSERT_TRUE(RESERVA_APOS_MS < 45000);
}

// O livro-caixa e da MAQUINA, e a pagina HOJE mostra o do master (`works`).
// As semanas seguem o mesmo dono, ate quando o master nao as publica: o
// quadrado de hoje no calendario tem que bater com o custo da pagina HOJE.
void test_historico_do_pc2_nao_entra(void) {
    Status base, pc2;
    pc2.historico.known = true;
    pc2.historico.dias[34] = 50;
    fundirAgentes(base, pc2);
    TEST_ASSERT_FALSE(base.historico.known);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_soluco_do_master_nao_entrega_a_tela_ao_pc2);
    RUN_TEST(test_master_calado_de_verdade_passa_a_vez_ao_pc2);
    RUN_TEST(test_fusao_concatena_e_carimba_origem);
    RUN_TEST(test_bloqueado_do_pc2_vai_para_o_topo);
    RUN_TEST(test_sem_contexto_vai_para_o_fim_do_estado);
    RUN_TEST(test_bloqueio_do_master_vence);
    RUN_TEST(test_bloqueio_do_pc2_quando_master_nao_tem);
    RUN_TEST(test_marcar_origem_carimba_tudo);
    RUN_TEST(test_captura_do_pc2_atravessa_a_fusao);
    RUN_TEST(test_captura_do_master_vence);
    RUN_TEST(test_marcar_origem_carimba_a_captura);
    RUN_TEST(test_limite_lembrado_cede_ao_do_pc2_que_esta_vendo);
    RUN_TEST(test_limite_vivo_do_master_continua_mandando);
    RUN_TEST(test_leitura_viva_mais_nova_do_pc2_vence);
    RUN_TEST(test_leitura_viva_mais_nova_do_master_fica);
    RUN_TEST(test_sem_idade_o_master_vivo_continua);
    RUN_TEST(test_lembranca_nao_troca_de_lembranca);
    RUN_TEST(test_janela_desconhecida_no_master_aceita_a_do_pc2);
    RUN_TEST(test_historico_do_pc2_nao_entra);
    return UNITY_END();
}
