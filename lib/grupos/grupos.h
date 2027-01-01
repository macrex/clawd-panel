#pragma once
#include <string>
#include <vector>
#include "status.h"

// A lista de sessoes agrupada por CLI, pronta para desenhar.
//
// POR QUE ISTO EXISTE
// O card mostrava uma lista corrida de agentes e nao dizia de que conta cada um
// vinha. Agrupar por CLI resolve isso e ainda dispensa o chip laranja do agente
// em cada linha — o cabecalho do grupo ja diz o que ele dizia.
//
// POR QUE E POR CLI, E NAO POR PROVEDOR DO MODELO
// O Antigravity (`agy`, para o herdr) roda modelo de outro provedor:
// `claude-opus-4-6-thinking` foi medido rodando dentro dele. Agrupar por
// provedor do modelo poria esse agente sob o rotulo "Max 5x", e ele NAO consome
// o Max 5x — a tela afirmaria falso.
//
// POR QUE A LIB E NAO O SERVIDOR
// A placa funde duas APIs (ver fusao.h). Agrupar antes da fusao daria dois
// grupos "CLAUDE", um por maquina.
namespace grupos {

// O plano de uma conta, como o /status o publica.
struct Plano {
    std::string agente;   // "claude", "codex", "agy" — como o herdr os nomeia
    std::string rotulo;   // "Max 5x", "Free", "AI Pro"
};

// Uma linha da lista: ou um cabecalho de grupo, ou um agente.
//
// Uma estrutura so para as duas coisas, e nao duas listas paralelas: quem
// desenha percorre de cima para baixo somando altura, e com listas separadas
// essa soma precisaria intercalar as duas na mao — que e exatamente o bug de
// contagem que o `+N` do rodape sofreria.
struct Linha {
    bool        cabecalho = false;
    std::string rotulo;              // "CLAUDE", so quando cabecalho
    // O nome CRU da CLI, em minusculo ("claude", "codex", "agy"). So quando
    // cabecalho. Existe ao lado do `rotulo` porque quem desenha escolhe o icone
    // e a cor da marca por ele, e nao pela versao maiuscula de exibicao —
    // casar por `rotulo` obrigaria a UI a desfazer a capitalizacao que esta
    // funcao acabou de fazer.
    std::string cli;
    std::string plano;               // "Max 5x", so quando cabecalho; vazio = desconhecido
    int         contagem  = 0;       // agentes do grupo, so quando cabecalho
    int         agente    = -1;      // indice em Status::agents, so quando !cabecalho
};

struct Lista {
    std::vector<Linha> linhas;
    // O plano a mostrar ao lado do rotulo do card quando ha UM provedor so.
    // Vazio quando ha dois ou mais — ai cada cabecalho mostra o seu.
    std::string        planoUnico;
};

// Monta a lista. Com um provedor so NAO gera cabecalho nenhum: o card fica
// identico ao de hoje e o plano vai para `planoUnico`. O caso de um provedor e
// o mais comum e o mais apertado (o card deitado cabe quatro sessoes), e
// gastar 12 px de cabecalho para dizer "CLAUDE" numa tela onde tudo e Claude
// seria pagar caro por nada.
//
// Ordem dos grupos: claude primeiro, o resto alfabetico. Dentro do grupo, a
// ordem que a lista ja tinha — que e a de urgencia (blocked, working, idle),
// decidida no servidor e preservada pela fusao.
Lista montarLista(const std::vector<Agent> &agents,
                  const std::vector<Plano> &planos);

// Quantas LINHAS de `l` cabem em `altura`, e quantos AGENTES ficaram de fora.
//
// Mora aqui e nao na UI porque as duas telas (deitada e em pe) fazem a mesma
// conta com passos diferentes, e ela tem uma sutileza: um cabecalho cujo grupo
// inteiro ficou de fora NAO e desenhado — um titulo sozinho sem nenhuma linha
// embaixo dele parece defeito.
// ---- A ordem da FILA DE ATENCAO (a tela deitada que sobe da primeira) ----
// O degrau de uma sessao, do que mais pede voce ao que menos pede:
//   0 ESPERA  — bloqueada, esperando resposta;
//   1 PRONTO  — o turno acabou e ninguem viu (`done`);
//   2 RODANDO — trabalhando: nao ha o que fazer por ela ainda;
//   3 PARADO  — ociosa ja vista, ou estado desconhecido.
//
// A precedencia e a de `corDoEstado` na UI (Working vence `done`): a faixa de
// estado e o rotulo da linha dizem a mesma coisa e nao podem discordar.
int degrauNaFila(const Agent &a);

// Os INDICES de `agents` na ordem da fila: por degrau, e na ordem da API dentro
// de cada um. Estavel porque a fila corta em quatro, e uma sessao que nao mudou
// de estado nao pode trocar de lugar entre polls.
std::vector<int> ordemDaFila(const std::vector<Agent> &agents);

// ---- Os agentes em cena ----
// Em INDICES de `agents`. Primeiro quem roda, depois quem espera voce, quem acabou
// agora e, no fim, quem parou. Dentro de cada grupo a ordem e a do id, e nao a da API:
// so muda de lugar quem muda de estado. Com mais de `vagas`, a ultima e da contagem ("+N"), e quem entra e o comeco da fila
// de atencao — a que pede voce nunca e a que sobra.
std::vector<int> agentesEmCena(const std::vector<Agent> &agents, int vagas);

// Terminou ha menos de cinco minutos, ou ninguem viu ainda (`done`, que so o
// herdr sabe). `hasApiMs` separa quem acabou um turno de quem so abriu.
const int ACABOU_AGORA_S = 5 * 60;
bool acabouAgora(const Agent &a);

int cabemLinhas(const std::vector<Linha> &l, int altura,
                int hCabecalho, int hAgente, int &foraN);

}
