#include <Arduino.h>
#include <utility>
#include "display.h"
#include "storage.h"
#include "assets.h"      // os sprites na flash; a flash manda, o cartao completa
#include "configstore.h"   // a config guardada na NVS, para o cartao que falha
#include "touch_axs.h"
#include "net.h"
#include "ui.h"
#include "app_config.h"
#include "gesture.h"
#include "acao.h"        // decidirGesto: o que cada gesto significa AQUI
#include "clawd.h"
#include "nivel.h"
#include "reset_watch.h"
#include "relogio.h"
#include "limpeza.h"
#include "falha.h"       // motivoDaFalha: por que o painel esta sem dado
#include "view_model.h"     // semSessao: quem decide se o Clawd dorme
#include "cache.h"
#include "retrato.h"    // o ultimo status bom, na NVS e nao no cartao
#include "hora.h"
#include "som.h"
#include "ajustes.h"     // o painel de ajustes e a janela da noite
#include "eventos.h"     // o que mudou entre dois polls: festa da turma e som
#include "descanso.h"    // as telas do quadro: cobrinha e aquario

namespace {

AppConfig       cfg;
GestureDetector gestos;
// Entre o sensor e tudo o que le o dedo: o AXS15231B pisca "nenhum ponto" com o
// dedo apoiado (ver lib/gesture/gesture.h).
FiltroDeSoltura filtroToque;
Status          last;              // ultimo status bom conhecido
bool            haveLast   = false;
uint32_t        lastOkMs   = 0;    // quando a API respondeu pela ultima vez
uint32_t        lastPollMs = 0;
int             staleSec   = 0;    // 0 = dado fresco
int             page       = 0;
bool            fatal      = false;  // sem config: nao ha o que fazer

// A hora que a API mandou, guardada separada do resto do payload.
//
// Ela nao vive mais dentro de `last.clock`: quem escreve ali agora e o relogio
// da placa, uma vez por segundo. Este aqui e o PLANO B — vale enquanto o SNTP
// nao sincronizou, que e o caso de uma rede sem saida para a internet.
Clock           clockDaApi;
uint32_t        ultimoRelogioMs = 0;

// Os prazos CRUS das duas janelas, como a API os mandou. Eles existem porque o
// envelhecimento nao pode comer a si mesmo: `last.session`/`last.week` sao
// reescritos a cada segundo, e a conta tem que partir sempre do valor original
// menos a idade — nunca do valor ja envelhecido.
Metric          sessionDaApi, weekDaApi;

// A limpeza dita pela API, guardada crua pela mesma razao: `last.cleaning` e o
// que a TELA ve, e ele pode ser apagado pelo teto local (ver limpeza.h) sem que
// isso apague a lembranca de que a API continua dizendo que limpa.
bool            cleaningDaApi = false;
LimpezaWatch    limpezaWatch;

// O retrato do ultimo status bom, para o boot com o servidor fora. Onde ele
// mora e assunto de src/retrato.h — aqui so a memoria da ligada atual.
bool            cacheTentado = false;
uint32_t        cacheSalvoMs = 0;    // 0 = nunca gravou nesta ligada
// Quantos segundos o dado ja tinha quando entrou na memoria. Zero no caminho
// normal (a rede acabou de responder) e a idade do arquivo quando ele veio do
// cartao — sem isto, um retrato de tres horas apareceria como recem-chegado.
int             idadeBaseSeg = 0;

// O nivel do Clawd. Só o tempo de convivio mora aqui — turnos e custo vem da
// API, que ja os tem inteiros.
nivel::Estado   nivelEstado;
uint32_t        contatoDesdeMs = 0;   // 0 = nao esta contando agora
uint32_t        salvoEmMs      = 0;
uint32_t        contatoSalvo   = 0;   // o que ja foi para o cartao
float           xpDoDia        = 0;   // ganho desde a virada, para a quarta tela

// Guarda o ID e nao o indice: a lista vem ordenada por contexto e reordena
// sozinha, entao um indice fixo faria a selecao pular de agente sem ninguem
// tocar nela. Vazio = mostra o primeiro.
std::string selectedId;

// Botao de limpeza: instante em que o primeiro toque armou, ou 0 se desarmado.
//
// Dois toques, e nao um. O painel vive na parede e este e o unico controle que
// AGE sobre uma sessao — uma manga de camisa passando por cima nao pode
// interromper um turno de trabalho. Desarma sozinho em BTN_ARMADO_MS, para nao
// ficar uma armadilha carregada esperando o proximo esbarrao.
uint32_t armadoMs = 0;
const uint32_t ARMADO_MS = 3000;

// Quando o ultimo comando saiu. O botao fica surdo por um instante depois de
// disparar: a API leva um ciclo de poll para acender `cleaning`, e sem esta
// trava um dedo hesitante mandaria a segunda compactacao dentro dessa janela,
// quando a tela ainda nao tem como mostrar que a primeira ja foi.
uint32_t disparoMs = 0;
const uint32_t SURDO_MS = 6000;

// Opcao do bloqueio esperando confirmacao: o NUMERO dela, ou 0. Junto com o
// `seq` da pergunta em que ela foi armada.
//
// O `seq` e o que impede o pior caso desta tela: a pergunta troca entre o
// primeiro toque e o segundo, e o segundo aprova a pergunta NOVA com a escolha
// da antiga. Guardar o seq e compara-lo antes de enviar transforma isso em um
// botao que simplesmente desarma.
int      opcaoArmada  = 0;
int      opcaoSeq     = 0;
uint32_t opcaoDesdeMs = 0;
// O seq da ultima pergunta ja respondida daqui. Fecha a pergunta na hora, sem
// esperar o servidor confirmar que ela saiu no proximo /status.
int      respondidoSeq = -1;

// ---- Os modos da tela: fila, painel de ajustes e noite ----
// Quem guarda o estado e o laco; a UI recebe por ui::fila/ajustes/noite.
bool modoFila       = false;   // a primeira tela deitada mostra a fila
bool ajustesAbertos = false;   // o painel de ajustes esta por cima
bool noite          = false;   // o modo noite apagou a tela
bool modoQuadro     = false;   // o quadro de descanso toma a tela inteira

// O que o painel escolheu, lido da NVS no boot (ver configstore::lerEscolhas).
ajustes::Escolhas escolhas;

// Todo gesto e alguem olhando: ele segura o painel aberto e a tela da noite
// acesa. O painel fecha sozinho depois de PAINEL_MS sem toque — aberto e
// esquecido, ele esconderia a pagina ate o proximo dedo. A noite volta depois
// de ACORDADA_MS sem toque e sem evento.
uint32_t ultimoGestoMs = 0;
uint32_t acordadaAte   = 0;   // 0 = ninguem acordou a tela
const uint32_t PAINEL_MS   = 20000;
const uint32_t ACORDADA_MS = 30000;

// O SILENCIO do painel: uma hora sem som, so em memoria. Um reboot devolve o
// som, e esta certo — silencio esquecido ligado e aviso perdido amanha.
uint32_t silencioAte = 0;     // 0 = som livre
const uint32_t SILENCIO_MS = 60UL * 60UL * 1000UL;

// O brilho da tela ACESA: o degrau do painel quando alguem ja escolheu, o
// config.json enquanto ninguem escolheu.
uint8_t brilhoEscolhido() {
    return escolhas.degrau >= 0 ? ajustes::brilhoDoDegrau(escolhas.degrau)
                                : cfg.brightness;
}

// ---- Modo terminal ----
// Estado a parte e nao uma quinta pagina: aqui os swipes horizontais nao
// significam nada e o vertical rola o texto, o que e o oposto das paginas.
bool         modoTerminal = false;
std::string  termPane;
std::string  termTitulo;
TerminalTela termTela;

// O que derrubou o boot, guardado para a serial poder repetir.
//
// A tela sozinha nao serve a quem acabou de gravar pela USB: ali o que se tem
// na mao e o monitor serial, e um boot fatal deixava a serial COMPLETAMENTE
// muda. De fora, isso e indistinguivel de um app que nunca subiu — e leva a
// procurar defeito na gravacao quando o problema e o cartao.
const char *fatalTitulo  = nullptr;
std::string fatalDetalhe;

void bootFatal(const char *title, const std::string &detail) {
    fatal = true;
    fatalTitulo = title;
    fatalDetalhe = detail;
    ui::drawMessage(title, detail.c_str());
}

// A origem de um agente pelo id. 0 quando nao achar: mandar para o master e o
// comportamento de sempre, e um id sumido no meio do toque nao pode derrubar nada.
int origemDe(const std::string &id) {
    for (const Agent &a : last.agents)
        if (a.id == id) return a.origem;
    return 0;
}

void abrirTerminal() {
    const std::string pane = ui::paneDoSelecionado(last, selectedId);
    if (pane.empty()) return;          // sem pane nao ha tela para pedir

    modoTerminal = true;
    termPane     = pane;
    termTela     = TerminalTela();

    // Titulo: o repo do agente, que e como o usuario o chama. Cai no pane
    // quando o agente nao tem repo (um orfao que o herdr ve e nos nao).
    // A origem sai do MESMO agente: a tela dele mora na maquina dele.
    termTitulo = pane;
    int origem = 0;
    for (const Agent &a : last.agents) {
        if (a.paneId == pane) {
            origem = a.origem;
            if (!a.repo.empty()) termTitulo = a.repo;
            break;
        }
    }
    net::terminalAbrir(pane, ui::termCols(), ui::termRows(), origem);
}

void fecharTerminal() {
    modoTerminal = false;
    // O grid de cor sai da PSRAM junto com a tela: sao ~24 KB que so servem a
    // ela, e ela quase nunca esta aberta.
    ui::gridSoltar();
    termPane.clear();
    net::terminalFechar();
}

// Um toque num botao de opcao. Mesmo desenho do botao de limpeza: o primeiro
// arma, o segundo envia — o painel vive na parede, e aqui um esbarrao nao
// interrompe um turno, aprova uma permissao.
void tocarOpcao(int n, uint32_t now) {
    if (n <= 0 || !last.bloqueio.known) return;

    if (opcaoArmada != n) {
        opcaoArmada  = n;
        opcaoSeq     = last.bloqueio.seq;
        opcaoDesdeMs = now ? now : 1;
        return;
    }
    // A pergunta mudou debaixo do dedo. Desarma sem enviar: a escolha de uma
    // pergunta nao vale para outra, mesmo que o numero da opcao coincida.
    if (opcaoSeq != last.bloqueio.seq) {
        opcaoArmada = 0;
        return;
    }

    // O rotulo vai junto do numero, e e ele que a API confere contra a tela do
    // agente antes de apertar Enter.
    for (const Opcao &o : last.bloqueio.opcoes) {
        if (o.n != n) continue;
        net::responder(last.bloqueio.paneId, o.n, o.rotulo, last.bloqueio.origem);
        break;
    }
    // Fecha a pergunta na hora: guarda o seq respondido e apaga o bloqueio
    // corrente. Ele so reaparece se o servidor mandar um seq diferente.
    respondidoSeq = last.bloqueio.seq;
    last.bloqueio.known = false;
    opcaoArmada  = 0;
    opcaoDesdeMs = 0;
}

// Um toque no botao de limpeza. Chamado pelo toque simples E pelo duplo, e essa
// e a correcao de um defeito real: os dois toques da confirmacao sao, para o
// detector de gestos, um duplo toque — que na pagina 1 ja significava "proximo
// agente" desde antes do botao existir. Confirmar a limpeza trocava de agente.
void tocarBotaoLimpeza(uint32_t now) {
    // Ja esta varrendo, ou acabou de disparar: um segundo /compact no meio de
    // uma compactacao nao adianta nada e pode virar texto solto no prompt.
    if (last.cleaning) return;
    if (disparoMs && (now - disparoMs) < SURDO_MS) return;

    if (!armadoMs) {
        armadoMs = now ? now : 1;      // 0 significa desarmado
        return;
    }
    // O segundo toque dispara. A confirmacao de que funcionou vem do proximo
    // /status, no `cleaning` — e nao da nossa lembranca de ter mandado.
    const std::string alvo = (selectedId.empty() && !last.agents.empty())
                                 ? last.agents[0].id : selectedId;
    net::sendCommand(alvo, "compact", origemDe(alvo));
    armadoMs  = 0;
    disparoMs = now ? now : 1;
}

// Gira a tela. Dois toques no bicho do cabecalho, em qualquer pagina.
//
// A escolha nao e guardada no cartao: a placa liga sempre DEITADA, a pedido
// (ver display::begin). Isso e proposital e nao esquecimento — um painel que
// liga numa orientacao que depende do ultimo uso e um painel que se olha e nao
// se sabe por que esta assim.
void girarTela();   // implementada abaixo de tokenManual, que ela cancela

// ---- A tela do Token (limite estourado, so em pe) ----
// `tokenDispensado` guarda o toque duplo que mandou a tela embora. Ele rearma
// SOZINHO quando nenhum limite esta mais em 100% — o proximo estouro e um
// evento novo e merece a tela de novo.
bool tokenDispensado = false;

// ---- A tela de RESET (retrato) ----
// Uma janela de limite liberou: o bicho da vez toma a tela por 6 s, ou sai no
// toque. A do Token fica ate voce dispensar porque ela pede acao; esta so
// avisa que a acao voltou a ser possivel. Cada danca tem ~1,7 s de ciclo: em
// 5 s ela mal passava tres vezes, e em 10 o aviso ja tinha sido lido havia
// muito — 6 s dao as tres voltas e devolvem o painel.
const uint32_t RESET_MS = 6000;
uint32_t    resetAteMs  = 0;
const char *resetQual   = nullptr;
// Quem reconhece a virada da janela, poll a poll. Mora em lib/metrics porque
// e a unica forma de ter teste: aqui dentro do laco, o gatilho ficou dois dias
// escrito de um jeito que nunca disparava fora do ensaio.
ResetWatch resetWatch;
// E quem reconhece a MESMA virada com o servidor fora, pelo prazo que a placa
// conta sozinha. Os dois nunca falam juntos: o local so age com dado velho.
PrazoWatch prazoWatch;

// ---- O cartaz de sessao nova ----
// Ids ja vistos, para saber quem chegou agora. Vale por NOVO_MS depois da
// primeira aparicao.
const uint32_t NOVO_MS = 3000;
const size_t   VISTOS_MAX = 16;
std::string vistos[VISTOS_MAX];
uint32_t    vistosMs[VISTOS_MAX] = {0};
size_t      vistosN = 0;

// Marca em `s` quem apareceu agora. O primeiro poll NAO marca ninguem: no boot
// a lista inteira e nova, e um painel piscando cinco linhas no primeiro
// segundo nao avisa nada.
void marcarNovos(Status &s, uint32_t now, bool primeiro) {
    for (Agent &a : s.agents) {
        if (a.id.empty()) continue;
        size_t i = 0;
        for (; i < vistosN; i++) if (vistos[i] == a.id) break;
        if (i == vistosN) {
            if (vistosN < VISTOS_MAX) {
                vistos[vistosN]   = a.id;
                vistosMs[vistosN] = primeiro ? 0 : (now ? now : 1);
                vistosN++;
            } else {
                // Lista cheia: descarta a marca mais velha. Perder a marca de
                // "novo" e barato; perder o id faria o agente piscar de novo.
                size_t velho = 0;
                for (size_t k = 1; k < VISTOS_MAX; k++)
                    if (vistosMs[k] < vistosMs[velho]) velho = k;
                vistos[velho]   = a.id;
                vistosMs[velho] = primeiro ? 0 : (now ? now : 1);
            }
            i = vistosN ? vistosN - 1 : 0;
        }
        for (size_t k = 0; k < vistosN; k++)
            if (vistos[k] == a.id)
                a.novo = vistosMs[k] && (now - vistosMs[k]) < NOVO_MS;
    }
}
// A tela tambem abre POR VONTADE, com o duplo toque no percentual da semana —
// para conferir os prazos sem esperar o estouro. O manual nao rearma nada: ele
// nasce e morre pelo toque.
bool tokenManual = false;

bool telaResetAtiva(uint32_t now) {
    if (!display::retrato() || !haveLast || clawd::resetW() <= 0) return false;
    return resetAteMs && now < resetAteMs;
}

// A tela do Cartman acabou de sair de cena?
//
// Ela morre pelo RELOGIO, e nao por um toque, e essa e a diferenca que custou
// um defeito: sem ninguem pedindo o redesenho completo no instante da saida, a
// tela dele ficava no ar e o redrawAnimacao — que volta a desenhar a turma assim
// que ela nao esta mais ativa — ia pintando os quatro por cima da cabeca dele.
// Os icones voltavam antes do resto da tela.
bool resetEstavaAtiva = false;

bool resetAcabouAgora(uint32_t now) {
    const bool ativa = telaResetAtiva(now);
    const bool saiu  = resetEstavaAtiva && !ativa;
    resetEstavaAtiva = ativa;
    return saiu;
}

// Vale nas DUAS orientacoes desde que a tela ganhou o molde deitado (bicho a
// esquerda, prazos a direita — ver ui.cpp, drawTelaBichoDeitado). Enquanto ela
// so existia em pe, a placa — que liga deitada — nunca avisava o estouro.
bool telaTokenAtiva() {
    if (!haveLast || clawd::tokenW() <= 0) return false;
    if (tokenManual) return true;
    return !tokenDispensado && ui::limiteEstourado(last);
}

// ---- A tela de SERVIDOR FORA ----
// O outro lado calou. Nao e "a rede esta lenta": e o Claude Code fechado, a API
// derrubada ou o PC desligado, e a diferenca entre isso e um painel travado e a
// unica coisa que quem olha precisa saber naquele momento.
//
// 45 s, e NAO os tres polls perdidos que acendem o aviso do rodape.
//
// Os dois limiares mediam a mesma coisa e pagavam precos muito diferentes. O
// rodape esmaece um numero e escreve a idade: errar por um soluco de rede custa
// nada. Esta aqui TOMA A TELA INTEIRA, e com as duas fontes configuradas uma
// volta ruim ja custa ate 6 s sozinha — 3 s de connect timeout no master mais
// 3 s no PC2 (ver net.cpp). Com o limiar de 6 s, um poll lento entrava no
// criterio por construcao, e o painel piscaria a tela cheia por nada.
//
// 45 s tambem tem significado proprio: passou disso, nao foi uma volta ruim.
const uint32_t OFFLINE_MS = 45000;

bool servidorFora(uint32_t now) {
    return (now - lastOkMs) > OFFLINE_MS;
}

// O toque duplo mandou a tela embora. Rearma SOZINHO quando o servidor volta —
// a proxima queda e um evento novo e merece o aviso de novo, pela mesma regra
// do `tokenDispensado`.
bool offlineDispensado = false;

// O arquivo nao esta residente (ver clawd.h): a primeira queda le o cartao, e a
// volta do servidor devolve os ~150 KB. Este par de flags evita tentar a leitura
// a cada volta do laco quando o arquivo simplesmente nao existe.
bool offlineCarregado = false;
bool offlineFalhou    = false;

// A tela tambem abre POR VONTADE, pelo duplo toque no anel da SESSAO da
// primeira tela deitada — o irmao do `tokenManual`, que mora no anel da semana.
// Ela e a unica das telas de bicho que nao tinha como ser vista sob demanda: as
// outras duas ja tinham ensaio, e esta dependia de o servidor cair de verdade.
bool offlineManual = false;

// ---- Quantas vezes por segundo a fileira REALMENTE sai para a tela ----
// Nasceu de uma investigacao onde dois ajustes no ritmo dos sprites (o rearme
// que acumula sobra e o `frame_ms` mais baixo) nao mudaram nada visivel: o
// gargalo real era um TERCEIRO teto (`ENVIO_MIN_MS`, em clawd.cpp), que so
// deixava a tela ser atualizada 10 vezes por segundo, nao importa quao rapido
// os contadores andassem por baixo do pano. Sem medir o ENVIO em si — e nao o
// ritmo do arquivo nem a volta do laco — aquele defeito ficava invisivel.
uint32_t g_enviosFaixa = 0;

// Le e zera, a cada 5 s (ver pulso()). Zerar aqui e nao no pulso mesmo mantem
// os dois contadores deste tipo (este e `voltas`) com a mesma forma.
uint32_t enviosFaixaJanela() {
    const uint32_t v = g_enviosFaixa;
    g_enviosFaixa = 0;
    return v;
}

// O Clawd dorme por DOIS motivos, e a tela e a mesma porque o recado e o mesmo:
// nada esta acontecendo. Ou o servidor calou (acima), ou ele responde e nao ha
// sessao nenhuma publicando (`semSessao`).
//
// O segundo e o comum — fechar o Claude Code —, e era justamente o que nao
// acionava a tela: ele caia num aviso de texto na P0, e o bicho so aparecia na
// queda de rede, que quase nunca acontece.
bool clawdDorme(uint32_t now) {
    // `haveLast` como na tela do Token: esta tela e a porta para o ultimo
    // retrato bom, e sem retrato nenhum ela nao guarda nada — ali quem fala e a
    // mensagem de boot, que diz o que esta faltando em vez de mostrar um bicho
    // na frente de uma tela vazia.
    if (!haveLast || offlineDispensado) return false;
    if (!offlineManual && !servidorFora(now) && !semSessao(last)) return false;
    return clawd::offlineW() > 0;
}

void girarTela() {
    display::setRetrato(!display::retrato());
    // A PAGINA FICA, sem traducao: as cinco primeiras existem nas duas
    // orientacoes, na mesma ordem. So as do fim (Semanas e Hoje) sao deitadas:
    // girando nelas, a tela em pe abre na primeira.
    if (page >= ui::paginas()) page = 0;
    //
    // As duas telas armadas A MAO morrem no giro. Elas ja existem nas duas
    // orientacoes, entao nao e mais uma questao de a tela nao caber la: girar e
    // a saida de emergencia deste painel, e uma saida que devolve o mesmo bicho
    // na outra orientacao nao e saida.
    tokenManual   = false;
    offlineManual = false;
}

// Avanca para o proximo agente, circulando.
void proximoAgente() {
    if (last.agents.empty()) return;
    size_t atual = 0;
    for (size_t i = 0; i < last.agents.size(); i++)
        if (last.agents[i].id == selectedId) { atual = i; break; }
    selectedId = last.agents[(atual + 1) % last.agents.size()].id;
}

// ---- As fatias do laco ----
//
// O `loop()` tinha 858 linhas numa funcao so, e as fatias abaixo sao a leitura
// dele em voz alta: cada uma faz uma coisa e diz qual no nome. Elas ficam neste
// mesmo arquivo e neste mesmo namespace de proposito — TODO o estado do painel
// mora aqui, e leva-las para outro modulo obrigaria a expor esse estado, que e
// pior do que o problema que se quer resolver.
//
// As definicoes vem depois do `loop()` para que ele continue sendo a primeira
// coisa que se le no arquivo.
void tratarToque(uint32_t now, const TouchPoint &t, bool &redraw);
void restaurarDoCartao(uint32_t now, bool &redraw);
bool colherRede(uint32_t now, bool &redraw);
void andarSemAApi(uint32_t now, bool &redraw);
void atualizarTurnos(uint32_t now, bool &redraw);
void contarConvivio(uint32_t now, bool &redraw);
void vigiarTarefaDeRede(uint32_t now);
void vigiarModos(uint32_t now, bool &redraw);
void animarClawd(uint32_t now, bool dedoNaTela, bool &redraw);
void carregarOuSoltarOffline(uint32_t now, bool &redraw);
void desenhar(uint32_t now, bool redraw);
void pulso(uint32_t now);
void atenderCaptura();
void gravarArquivoBaixado();

}  // namespace

void setup() {
    Serial.begin(115200);

    // NUNCA bloquear escrevendo na serial.
    //
    // Com USB CDC nativo, se ninguem estiver lendo do outro lado, o buffer de
    // transmissao enche e Serial.printf ESPERA. Medido: 4 segundos de laco
    // parado, com rede e desenho zerados. O diagnostico que eu tinha acabado de
    // adicionar para caçar travamentos virou a maior causa de travamento — e so
    // aparecia quando o monitor estava FECHADO, ou seja, exatamente quando eu
    // nao estava olhando.
    //
    // Timeout zero: se nao cabe, o texto e descartado. Perder uma linha de log
    // e irrelevante; perder o toque por 4 segundos nao e.
    Serial.setTxTimeoutMs(0);

    if (!display::begin(200)) { Serial.println("display falhou"); return; }
    touch::begin();
    ui::drawMessage("INICIANDO", "");

    // A config vem do cartao; a NVS e a RESERVA.
    //
    // O painel morria quando o cartao nao montava: parava em SEM CONFIG e ficava
    // ali ate alguem desligar a bateria. O `0x107` desta placa ja fez isso
    // quatro vezes, e a quarta foi o suficiente — o cartao deixa de ser uma
    // dependencia para SUBIR e volta a ser o que sempre deveria ter sido, uma
    // dependencia para os SPRITES.
    //
    // Sem cartao o painel sobe sem a turma e sem o Clawd, exatamente como ele ja
    // sobe quando um arquivo de sprite falta. O que se ganha e hora, limites e
    // agentes na tela, em vez de um cartaz parado.
    const bool temCartao = storage::begin();
    if (!temCartao) Serial.println("sd: nao montou — tentando a reserva da NVS");

    // Depois do cartao e nao antes: a serial ja disse se o cartao montou, e a
    // linha dos assets ao lado dela deixa o boot dizendo de onde os sprites vao
    // sair nesta ligada.
    assets::begin();

    std::string raw;
    bool doCartao = false;
    if (temCartao && storage::readFile("/config.json", raw)) {
        cfg = parseConfig(raw.c_str());
        doCartao = cfg.valid;
        if (!doCartao) Serial.printf("config: cartao invalido (%s)\n",
                                     cfg.error.c_str());
    }

    if (doCartao) {
        // O cartao MANDA, e a reserva o segue: assim editar o config.json
        // continua sendo o jeito de mudar qualquer coisa, e a NVS nunca fica
        // com uma verdade mais velha do que a que acabou de ser lida.
        configstore::guardar(cfg);
    } else {
        cfg = configstore::ler();
        if (cfg.valid)
            Serial.println("config: subindo pela reserva da NVS, sem cartao");
    }

    if (!cfg.valid) {
        // Agora sim nao ha o que fazer: nem cartao, nem reserva. E a mensagem
        // diz QUAL das duas faltou, porque as acoes sao diferentes — uma pede o
        // cartao de volta, a outra pede um boot com ele funcionando.
        bootFatal("SEM CONFIG",
                  temCartao ? cfg.error
                            : "cartao fora e a NVS nunca guardou uma reserva");
        return;
    }

    // PARA ONDE ESTA PLACA APONTA, dito no boot. Uma `url2` velha — o IP da
    // outra maquina mudou de DHCP — nao tem sintoma nenhum na tela: os cartoes
    // dela simplesmente nao aparecem, igualzinho a nao haver sessao la. Sem
    // esta linha, a unica forma de ler o que o cartao diz e tirar o cartao.
    // A SENHA NAO ENTRA, e o resto entra inteiro: e a unica leitura do cartao
    // que existe sem tirar o cartao, e e dela que sai o arquivo novo quando
    // alguem for trocar um campo pelo ar (ver o `config.json` em net.cpp).
    Serial.printf("config: ssid=%s url=%s url2=%s poll=%lums brilho=%u tz=%s ntp=%s\n",
                  cfg.ssid.c_str(), cfg.url.c_str(),
                  cfg.url2.empty() ? "(sem segunda fonte)" : cfg.url2.c_str(),
                  (unsigned long)cfg.pollMs, (unsigned)cfg.brightness,
                  cfg.tz.c_str(), cfg.ntp.c_str());

    // O degrau escolhido no painel vale sobre o `brightness` do cartao (ver
    // brilhoEscolhido); sem escolha, e o do cartao como sempre foi.
    escolhas = configstore::lerEscolhas();
    ui::tema(escolhas.tema);
    display::setBrightness(brilhoEscolhido());

    // Arquivo ausente ou ilegivel deixa o estado zerado, e isso e proposital:
    // um painel que nao sobe por causa de um contador seria pior do que um
    // contador perdido.
    nivel::carregar(nivelEstado);
    contatoSalvo = nivelEstado.contatoS;

    // Depois da config e antes da rede: se faltar, o painel funciona igual e a
    // pagina 3 diz o que esta faltando. Um caranguejo ausente nao e motivo
    // para a placa parar.
    clawd::begin();
    if (!clawd::ready()) Serial.printf("clawd: %s\n", clawd::erro());

    ui::drawMessage("CONECTANDO", cfg.ssid.c_str());
    net::begin(cfg);
    // Logo depois da rede, e nao dentro dela: o SNTP nao e assunto da API. Nao
    // espera associacao — o cliente do lwIP acorda sozinho quando a interface
    // sobe (ver src/hora.h).
    hora::begin(cfg);
    // Ha segunda fonte? So entao o chip com a tag da maquina aparece — com uma
    // fonte so nao ha origem para distinguir. O TEXTO da tag vem do /status de
    // cada maquina, nao daqui.
    ui::duasFontes(!cfg.url2.empty());

    // Sem audio o painel segue mudo, e o botao SOM continua guardando a escolha.
    // A serial ja diz se o I2S subiu (ver som::iniciar).
    som::iniciar();
}

void loop() {
    if (fatal) {
        // O painel parou e a tela ja diz por que. Esta linha diz o mesmo para
        // quem esta do lado da USB — e no mesmo formato do pulso normal, para
        // que exista um leitor so (ver a skill `esp32-flash`, que grava e
        // depois le a serial para decidir o que quebrou).
        static uint32_t ultimoFatal = 0;
        const uint32_t agoraFatal = millis();
        if (ultimoFatal == 0 || agoraFatal - ultimoFatal >= 5000) {
            Serial.printf("pulso fatal=%s motivo=%s\n",
                          fatalTitulo ? fatalTitulo : "?",
                          fatalDetalhe.c_str());
            ultimoFatal = agoraFatal;
        }
        delay(1000);
        return;
    }

    const uint32_t now = millis();
    bool redraw = false;

    // Uma leitura de toque por volta, e ela atravessa as fatias: o gesto sai
    // daqui e a animacao das paginas caras congela enquanto ha dedo na tela.
    // FILTRADA antes de tudo: o gesto e a animacao tem que ver o mesmo dedo.
    TouchPoint t = touch::read();
    {
        const Leitura l = filtroToque.update(t.pressed, t.x, t.y, now);
        t.pressed = l.pressed;
        t.x = l.x;
        t.y = l.y;
    }

    tratarToque(now, t, redraw);
    restaurarDoCartao(now, redraw);
    if (!colherRede(now, redraw)) return;

    andarSemAApi(now, redraw);
    atualizarTurnos(now, redraw);

    contarConvivio(now, redraw);
    vigiarTarefaDeRede(now);
    // Antes da animacao: e daqui que sai se a noite (ou o painel) esta no ar, e
    // com eles no ar a animacao nao pinta nada.
    vigiarModos(now, redraw);

    animarClawd(now, t.pressed, redraw);
    if (modoQuadro) descanso::tick(now, t.pressed);

    carregarOuSoltarOffline(now, redraw);
    desenhar(now, redraw);

    atenderCaptura();
    gravarArquivoBaixado();
    pulso(now);

    // MEDIDO na placa pelo `pulso` (contador de voltas a cada 5 s): com este
    // delay em 20 ms a volta inteira custava ~58 ms, e nao os ~20 que o numero
    // sugeria — o resto e o trabalho de toda volta (leitura de toque, poll de
    // rede, e o `redrawAnimacao` da fileira, que dispara quase toda volta agora
    // que os sprites pedem 50 ms por quadro). Baixar para 8 ms nao muda esse
    // trabalho: so devolve os 12 ms que o `delay` estava segurando a toa,
    // levando a volta para ~46 ms e o toque de ~17 para ~22 leituras por
    // segundo.
    //
    // Enquanto o bicho da tela de reset dança, o numero continua outro: ali
    // cada volta E um quadro, e os 20 ms parados comeriam um terço dos 70 que
    // o arquivo mais rapido da. A tela e curta e nao tem gesto para perder —
    // ela morre pelo relogio, e o unico controle que sobra e o giro, que
    // continua sendo lido a cada volta.
    delay(telaResetAtiva(now) ? 2 : 8);
}

namespace {





void fecharAjustes() {
    ajustesAbertos = false;
    ui::ajustes(false);
}

// A unica porta de entrada e saida da noite: o backlight, a UI e o que a tela
// apagada nao pode deixar aberto andam juntos.
void aplicarNoite(bool v) {
    noite = v;
    ui::noite(v);
    display::setBrightness(v ? ajustes::BRILHO_NOITE : brilhoEscolhido());
    if (!v) return;
    // O painel fecharia no escuro de qualquer jeito (20 s), e o TERMINAL nao
    // pode ficar: a API segura a largura do pane enquanto a tela esta aberta, e
    // o terminal de quem esta no PC passaria a noite estreito.
    if (ajustesAbertos) fecharAjustes();
    if (modoTerminal) fecharTerminal();
}

// O ajuste tocado no painel (n = ui::ajusteAt; ids em lib/ajustes).
void tocarAjuste(int n, uint32_t now) {
    // Um degrau de brilho: aplica na hora e guarda. O painel fica aberto — da
    // para ir tocando ate achar o degrau certo.
    if (n >= 0 && n < ajustes::DEGRAUS) {
        escolhas.degrau = n;
        display::setBrightness(brilhoEscolhido());
        configstore::guardarEscolhas(escolhas);
        return;
    }
    if (n >= ajustes::TEMA_0) {
        escolhas.tema = n - ajustes::TEMA_0;
        configstore::guardarEscolhas(escolhas);
        ui::tema(escolhas.tema);
        // A Vila de papel chama a turma do South Park; os outros ficam com a que esta.
        while (escolhas.tema == ajustes::PAPEL &&
               strcmp(clawd::temaEmCena(), "south park") && clawd::trocarTema()) {}
        fecharAjustes();
        return;
    }
    switch (n) {
        case ajustes::SOM:
            escolhas.som = !escolhas.som;
            configstore::guardarEscolhas(escolhas);
            break;
        case ajustes::NOITE:
            escolhas.noite = !escolhas.noite;
            configstore::guardarEscolhas(escolhas);
            break;
        // Fecha ANTES de girar: a geometria do painel e da outra orientacao.
        case ajustes::GIRAR: fecharAjustes(); girarTela(); break;
        // O segundo toque devolve o som antes da hora.
        case ajustes::SILENCIO:
            silencioAte = ajustes::noPrazo(silencioAte, now)
                              ? 0 : (now ? now : 1) + SILENCIO_MS;
            break;
        // Fecha ANTES: a foto e do quadro que estiver no ar quando o pedido
        // voltar no /status, e com o painel aberto ela sairia com ele.
        case ajustes::FOTO: fecharAjustes(); net::pedirFoto(); break;
        case ajustes::TEMA: ui::menuDeTemas(); break;
        default: break;    // Wi-Fi so informa
    }
}

// O primeiro gesto na tela da noite so acende. O prazo de ACORDADA_MS ja foi
// armado pelo proprio gesto (ver tratarToque); aqui e so acender.
void acordar() { aplicarNoite(false); }

// O QUADRO: as telas de descanso (src/descanso.h). Sempre abre na cobrinha.
int telaQuadro = descanso::COBRINHA;

void abrirQuadro(int passo) {
    modoQuadro = true;
    telaQuadro = paginaVizinha(telaQuadro, descanso::TELAS, passo);
    descanso::abrir(telaQuadro);
}

// Um evento de sessao: o som, e a tela da noite acesa para mostrar quem foi.
// Qual som (e se algum) e decisao de lib/ajustes.
void avisar(const Eventos &ev, uint32_t now) {
    if (!ev.prontos && !ev.esperas) return;
    acordadaAte = (now ? now : 1) + ACORDADA_MS;
    switch (ajustes::avisoDoPoll(ev.prontos, ev.esperas, escolhas.som,
                                 ajustes::noPrazo(silencioAte, now))) {
        case ajustes::Aviso::Pronto: som::tocar(som::Aviso::Pronto); break;
        case ajustes::Aviso::Espera: som::tocar(som::Aviso::Espera); break;
        case ajustes::Aviso::Nenhum: break;
    }
}

// O que o painel de ajustes mostra, lido na hora do desenho. O RSSI e da
// pilha do Wi-Fi, sem trafego: custa uma consulta ao driver, e so e pedido com
// o painel aberto.
ui::ValoresAjustes valoresDoPainel(uint32_t now) {
    ui::ValoresAjustes v;
    v.degrau      = ajustes::degrauDoBrilho(brilhoEscolhido());
    v.som         = escolhas.som;
    v.noite       = escolhas.noite;
    v.silencioMin = ajustes::minutosAte(silencioAte, now);
    v.wifi        = net::connected();
    v.rssi        = v.wifi ? net::rssi() : 0;
    return v;
}

// O toque, sempre responsivo e independente do ciclo de rede.
//
// O `TouchPoint` vem de fora porque a animacao tambem o le, la embaixo: quem
// mede o dedo tem que ser um so por volta, senao as duas leituras podem discordar
// dentro do mesmo quadro.
void tratarToque(uint32_t now, const TouchPoint &t, bool &redraw) {
    const Gesture g = gestos.update(t.pressed, t.x, t.y, now);

    // Qualquer gesto e alguem olhando (ver vigiarModos): segura o painel aberto
    // e a tela da noite acesa. Inclusive o que acorda a tela.
    if (g.kind != GestureKind::None) {
        ultimoGestoMs = now;
        acordadaAte   = (now ? now : 1) + ACORDADA_MS;
    }

    // A decisao — qual acao este gesto significa AQUI — mora em lib/gesture, com
    // teste. Ela era uma cadeia de quatorze `else if` dentro deste laco, e a
    // ORDEM dela carrega as regras: foi trocando duas de lugar que o botao de
    // limpeza quebrou quando nasceu. O que fica aqui e so o efeito de cada
    // acao, que e o que precisa de placa.
    //
    // Os hit-tests sao resolvidos ANTES e passam prontos: a geometria pede
    // canvas e fonte, e leva-la para lib/ traria o Arduino junto. Eles deixam de
    // ter curto-circuito, e isso custa umas contas por gesto — que acontece no
    // instante em que o dedo levanta, e nao a 50 Hz.
    Contexto ctx;
    ctx.modoTerminal = modoTerminal;
    ctx.page         = page;
    ctx.paginas      = ui::paginas();
    ctx.retrato      = display::retrato();
    ctx.haveLast     = haveLast;
    ctx.temBloqueio  = haveLast && last.bloqueio.known;
    ctx.telaReset    = telaResetAtiva(now);
    ctx.clawdDorme   = clawdDorme(now);
    ctx.telaToken    = telaTokenAtiva();
    ctx.noite          = noite;
    ctx.ajustesAbertos = ajustesAbertos;
    ctx.fila           = modoFila;
    ctx.quadro         = modoQuadro;

    if (g.kind != GestureKind::None) {
        ctx.noIconeCabecalho = ui::iconeCabecalhoAt(g.x, g.y);
        ctx.noSairTerminal   = ui::terminalSairAt(g.x, g.y);
        ctx.botaoTerminal   = ui::terminalBotaoAt(g.x, g.y);
        ctx.noPctSessao      = ui::pctSessaoAt(g.x, g.y);
        ctx.noPctSemana      = ui::pctSemanaAt(g.x, g.y);
        ctx.naTurma          = ui::turmaAt(g.x, g.y, page);
        ctx.inicioNoCabecalho = ui::cabecalhoAt(g.x0, g.y0);
        ctx.ajusteTocado     = ajustesAbertos ? ui::ajusteAt(g.x, g.y) : -1;
        if (haveLast) {
            ctx.opcaoP0         = ui::perguntaP0At(last, g.x, g.y);
            ctx.opcaoP1         = ui::opcaoAt(last, selectedId, g.x, g.y);
            ctx.noBotaoTerminal = ui::terminalButtonAt(last, selectedId, g.x, g.y);
            ctx.noBotaoLimpeza  = ui::cleanButtonAt(last, selectedId, g.x, g.y);
            ctx.agenteIndex     = ui::agentIndexAt(last, g.x, g.y);
            ctx.cartaoSessao    = ui::cartaoSessaoRetratoAt(last, g.x, g.y);
            ctx.linhaFila       = ui::linhaFilaAt(last, g.x, g.y);
        }
    }

    const Decisao d = decidirGesto(g.kind, ctx);
    const bool painelAntes = ajustesAbertos;
    switch (d.acao) {
        case Acao::Nada: break;

        case Acao::TerminalFechar: fecharTerminal(); redraw = true; break;

        case Acao::TerminalBotao:
            // 0 topo, 1 uma tela para tras, 2 uma para frente, 3 fim. O "topo"
            // e um pedido GRANDE de rolagem para tras, e nao uma posicao: quem
            // guarda onde o historico esta e o terminal do host, e fingir que
            // este lado sabe produziria um numero que discorda da tela (ver o
            // porque do delta em server/terminal.py).
            switch (d.n) {
                case 0: net::terminalRolar(+ui::termRows() * 8); break;
                case 1: net::terminalRolar(+ui::termRows() / 2); break;
                case 2: net::terminalRolar(-ui::termRows() / 2); break;
                default: net::terminalRolar(-ui::termRows() * 8); break;
            }
            break;
        // Meia tela por gesto. Uma tela inteira nao deixa referencia nenhuma
        // entre um arrasto e o outro, e ler texto corrido assim e desconfortavel.
        case Acao::TerminalRolarCima:  net::terminalRolar(+ui::termRows() / 2); break;
        case Acao::TerminalRolarBaixo: net::terminalRolar(-ui::termRows() / 2); break;

        // A volta e circular (ver paginaVizinha): da ultima volta a primeira.
        case Acao::PaginaProxima:
            page = paginaVizinha(page, ui::paginas(), +1);
            redraw = true;
            break;
        case Acao::PaginaAnterior:
            page = paginaVizinha(page, ui::paginas(), -1);
            redraw = true;
            break;

        case Acao::GirarTela: girarTela(); redraw = true; break;

        case Acao::DispensarReset: resetAteMs = 0; redraw = true; break;

        case Acao::DispensarOffline:
            // O painel que aparece atras e o ultimo retrato bom: dado velho, com
            // a idade dita no cabecalho.
            //
            // A PSRAM volta na hora. Quem dispensou nao vai reabrir a tela desta
            // queda, e 150 KB parados esperando isso nao se justificam.
            offlineDispensado = true;
            offlineManual     = false;
            if (offlineCarregado) {
                clawd::soltarOffline();
                offlineCarregado = false;
            }
            redraw = true;
            break;

        case Acao::EnsaiarReset:
            // Os mesmos segundos da tela de verdade (RESET_MS), e o mesmo
            // rodizio: cada ensaio traz o proximo personagem. E este o jeito de
            // ver os quatro sem esperar quatro janelas virarem.
            resetQual  = "SESSAO";
            resetAteMs = clawd::proximoReset() ? (now ? now : 1) + RESET_MS : 0;
            redraw = true;
            break;

        case Acao::DispensarToken:
            tokenManual     = false;
            tokenDispensado = true;
            redraw = true;
            break;

        case Acao::AbrirToken: tokenManual = true; redraw = true; break;

        // O sprite nao esta residente (ver clawd.h): quem le o cartao e
        // `carregarOuSoltarOffline`, na volta seguinte do laco. Ate ele chegar,
        // `clawdDorme` devolve falso por falta de bicho e a tela so nao abre —
        // que e o mesmo que acontece quando o arquivo nao existe.
        case Acao::AbrirOffline: offlineManual = true; redraw = true; break;

        // A troca de tema le o cartao e leva ~300 ms. Acontece aqui, no gesto, e
        // nunca dentro de um desenho.
        case Acao::TrocarTema:     if (clawd::trocarTema()) redraw = true; break;
        case Acao::TrocarTrabalho: if (clawd::trocarTrabalho()) redraw = true; break;

        case Acao::AbrirTerminal: abrirTerminal(); redraw = true; break;
        case Acao::BotaoLimpeza:  tocarBotaoLimpeza(now); redraw = true; break;
        case Acao::ProximoAgente: proximoAgente(); redraw = true; break;

        case Acao::TocarOpcao: tocarOpcao(d.n, now); redraw = true; break;

        case Acao::SelecionarAgente:
            selectedId = last.agents[d.n].id;
            redraw = true;
            break;

        case Acao::AbrirTerminalDoAgente:
            // Seleciona e abre de uma vez: `abrirTerminal` le o pane a partir de
            // `selectedId`, entao a selecao tem que vir primeiro. O indice ja
            // veio validado contra o tamanho da lista pelo hit-test, mas a
            // guarda fica — entre o toque e este ponto houve um poll.
            if (d.n >= 0 && d.n < (int)last.agents.size()) {
                selectedId = last.agents[d.n].id;
                abrirTerminal();
                redraw = true;
            }
            break;

        case Acao::AbrirFila:  modoFila = true;  ui::fila(true);  redraw = true; break;
        case Acao::FecharFila: modoFila = false; ui::fila(false); redraw = true; break;

        case Acao::AbrirAjustes:
            ajustesAbertos = true;
            ui::ajustes(true);
            redraw = true;
            break;
        case Acao::FecharAjustes: fecharAjustes(); redraw = true; break;
        case Acao::TocarAjuste: tocarAjuste(d.n, now); redraw = true; break;

        case Acao::Acordar: acordar(); redraw = true; break;

        case Acao::AbrirQuadro:
            telaQuadro = descanso::COBRINHA;
            abrirQuadro(0);
            break;
        case Acao::QuadroProximo:  abrirQuadro(+1); break;
        case Acao::QuadroAnterior: abrirQuadro(-1); break;
        case Acao::FecharQuadro:
            modoQuadro = false;
            descanso::fechar();
            redraw = true;
            break;
    }

    // O toque que FECHOU o painel (fora dele, ou GIRAR e FOTO) nao pode abrir
    // uma dupla: o segundo toque rapido cairia na pagina que acabou de
    // aparecer, como um duplo toque que ninguem deu nela.
    if (painelAntes && !ajustesAbertos) gestos.esquecerToque();
}

// O retrato do cartao, quando nao ha nada melhor.
void restaurarDoCartao(uint32_t now, bool &redraw) {
    // Uma placa que liga com o PC desligado nao tinha nada a dizer: `haveLast`
    // falso, tela "API FORA" e fim. A NVS guarda o ultimo retrato bom (ver
    // src/retrato.h e lib/metrics/cache.h) e ele entra aqui, uma vez, no boot.
    //
    // SO depois do SNTP: sem hora nao da para saber de quando e o retrato, e um
    // retrato sem idade na tela e um dado velho com cara de fresco — que e
    // exatamente o defeito que este trabalho inteiro foi corrigir.
    //
    // Uma tentativa so. Se nao existe ou nao serve, ele nao vai passar a servir
    // na volta seguinte, e reler a 50 Hz custaria caro.
    if (!haveLast && !cacheTentado && hora::sincronizada()) {
        cacheTentado = true;
        std::string  txt;
        Status       daNvs;
        int          idade = 0;
        if (retrato::ler(txt) &&
            lerCache(txt.c_str(), hora::agoraLocal(), daNvs, idade)) {
            last         = daNvs;
            haveLast     = true;
            lastOkMs     = now;
            idadeBaseSeg = idade;
            staleSec     = idade;
            sessionDaApi = last.session;
            weekDaApi    = last.week;
            last.clock   = hora::daTela(clockDaApi);
            redraw       = true;
            Serial.printf("cache: retrato de %d s atras\n", idade);
        } else {
            Serial.println("cache: sem retrato utilizavel na NVS");
        }
    }
}

// A rede: colhe o que a tarefa do outro nucleo ja trouxe.
//
// Devolve FALSO quando nao ha nada na tela alem da mensagem de boot — ai o
// laco termina a volta ali mesmo, que era o `return` que esta fatia tinha
// dentro dela quando morava no `loop()`.
bool colherRede(uint32_t now, bool &redraw) {
    // Nao bloqueia e nao espera. A requisicao custa 170-250 ms nesta placa e
    // antes rodava aqui dentro, cegando o toque a cada dois segundos.
    NetResult r;
    Status    s;
    if (net::takeResult(r, s)) {
        if (r == NetResult::Ok) {
            // ---- Quem acabou de terminar um turno, ou parou pedindo? ----
            // ANTES de `last = s`, que e a unica janela em que os dois estados
            // existem ao mesmo tempo.
            //
            // Isto existe para os EVENTOS — a comemoracao da turma e o som —,
            // que precisam de uma borda. O realce da linha nao passa por aqui:
            // ele desenha por `done`, que a API ja publica e que continua
            // verdadeiro enquanto ninguem viu. As regras (so conta quem
            // continua na lista, uma festa por sessao) moram em eventos.h.
            //
            // `haveLast` e o que cala o primeiro poll depois do boot: sem um
            // anterior, tudo pareceria novo. O retrato da NVS nao guarda
            // sessoes, entao ele tambem nao inventa evento nenhum.
            if (haveLast) {
                const Eventos ev = eventosDoPoll(last.agents, s.agents);
                for (int i = 0; i < ev.comemoracoes; i++) clawd::comemorar();
                avisar(ev, now);
            }

            // A janela virou? O detector guarda o poll anterior e devolve qual
            // delas — as regras, e o porque de cada uma, moram no
            // reset_watch.h. Ele e chamado SEMPRE, mesmo com a tela indisponivel:
            // e ele quem carrega o valor de comparacao do proximo poll.
            if (const char *qual = detectarReset(resetWatch, s)) {
                // O personagem muda a cada vez, e a leitura do cartao vem
                // ANTES do prazo: sem arquivo nenhum no rodizio nao ha tela
                // para armar.
                resetQual  = qual;
                resetAteMs = clawd::proximoReset() ? (now ? now : 1) + RESET_MS : 0;
                Serial.printf("clawd: janela %s virou -> tela de reset %s\n",
                              qual, resetAteMs ? "armada" : "SEM SPRITE");
            }

            marcarNovos(s, now, !haveLast);

            // A hora da API vira reserva. Sem isto o proximo poll devolveria o
            // relogio congelado da API para dentro de `last`, desfazendo o que
            // o contador da placa acabou de escrever. O mesmo para os prazos:
            // a partir daqui quem conta e a placa.
            //
            // As tres copias sobem para ANTES do `last = std::move(s)`: o move
            // esvazia `s`, e ler dele depois seria ler lixo. Um `Status` cheio
            // e uma lista de agentes mais vinte strings, e ele era copiado
            // inteiro aqui a cada dois segundos.
            clockDaApi    = s.clock;
            sessionDaApi  = s.session;
            weekDaApi     = s.week;
            cleaningDaApi = s.cleaning;
            // Numa rede sem saida para a internet o SNTP nunca chega e o
            // servidor local responde. O carimbo dele acerta o relogio, e e o
            // que destrava o cache: sem hora a placa nao sabe de quando e o
            // retrato do cartao, e um retrato sem idade nao entra na tela.
            // Nao faz nada quando o SNTP ja acertou.
            hora::semear(s.clock.epoch);

            // A resposta boa zera a idade de base: o que veio do cartao deixou
            // de ser a fonte no instante em que a rede voltou a falar.
            last = std::move(s); haveLast = true; lastOkMs = now; staleSec = 0;
            idadeBaseSeg = 0;
            last.clock = hora::daTela(clockDaApi);
            last.session.resets = prazoDaTela(sessionDaApi, 0);
            last.week.resets    = prazoDaTela(weekDaApi, 0);
            last.session.at     = horaDaVirada(sessionDaApi, 0, hora::agoraLocal());
            last.week.at        = dataDaVirada(weekDaApi, 0, hora::agoraLocal());
            // O limite liberou (reset chegou): a tela do Token rearma sozinha.
            // O proximo estouro e um evento novo e merece a tela de novo.
            if (!ui::limiteEstourado(last)) tokenDispensado = false;
            // Ja respondi esta pergunta? Suprime ate o servidor mandar outra
            // (seq diferente) ou remover o bloqueio — evita ela piscar de volta
            // no poll seguinte, antes de o servidor registrar a resposta.
            if (last.bloqueio.known && last.bloqueio.seq == respondidoSeq)
                last.bloqueio.known = false;
            clawd::select(last, true);
            redraw = true;

            // Pergunta NOVA traz a selecao para quem perguntou. Sem isto, a
            // pergunta ficaria escondida atras de uma selecao antiga e o painel
            // so mostraria "bloqueado" no menu, que e o que ele ja fazia.
            //
            // So a selecao, e nao a pagina: trocar de tela debaixo de quem esta
            // olhando outra coisa e mais intrusivo do que util, e o menu ja
            // pinta o bloqueado em vermelho de qualquer jeito.
            static int ultimoBloqSeq = 0;
            if (last.bloqueio.known && last.bloqueio.seq != ultimoBloqSeq) {
                ultimoBloqSeq = last.bloqueio.seq;
                for (const Agent &a : last.agents) {
                    if (a.id == last.bloqueio.agentId) {
                        selectedId = a.id;
                        break;
                    }
                }
            } else if (!last.bloqueio.known) {
                ultimoBloqSeq = 0;
            }
        } else if (haveLast) {
            // A API caiu, mas o ultimo valor ainda informa. Mantem na tela,
            // esmaecido, com a idade explicita — nunca um numero que finge
            // estar fresco.
            staleSec = idadeBaseSeg + (int)((now - lastOkMs) / 1000);
            redraw = true;
            // POR QUE nao ha dado novo, e nao so "nao ha". Cada motivo pede uma
            // acao diferente — o radio caido se resolve esperando, o processo da
            // API morto pede um comando no PC, a maquina desligada pede alguem
            // levantar. Com dado velho na tela o aviso vinha sempre como "SEM
            // CONTATO HA Ns", e as tres se disfarcavam de servidor lento.
            ui::marcarMotivo(motivoDaFalha(net::lastHttpCode(),
                                           net::lastFetchDurMs(),
                                           r != NetResult::NoWifi));
        } else if (r == NetResult::NoWifi) {
            ui::drawMessage("SEM WIFI", cfg.ssid.c_str());
            delay(20);
            return false;
        } else {
            // Nunca houve resposta: nao ha o que esmaecer.
            ui::drawMessage("API FORA", cfg.url.c_str());
            delay(20);
            return false;
        }
    }

    // O botao armado desarma sozinho. Sem isto ele ficaria carregado ate o
    // proximo toque, que pode ser dias depois e por acidente.
    if (armadoMs && (now - armadoMs) > ARMADO_MS) { armadoMs = 0; redraw = true; }

    // A opcao armada desarma pelos mesmos dois motivos, e um terceiro que so
    // existe aqui: o bloqueio saiu da tela (alguem respondeu no teclado) ou a
    // pergunta mudou. Deixar armada uma escolha de uma pergunta que nao esta
    // mais la e o unico jeito de este painel aprovar a coisa errada.
    if (opcaoArmada) {
        const bool sumiu = !last.bloqueio.known;
        const bool outra = last.bloqueio.seq != opcaoSeq;
        const bool velha = opcaoDesdeMs && (now - opcaoDesdeMs) > ARMADO_MS;
        if (sumiu || outra || velha) {
            opcaoArmada  = 0;
            opcaoDesdeMs = 0;
            redraw = true;
        }
    }
    return true;
}
// O tempo que anda SEM a API.
//
// Tudo o que esta funcao faz existe por causa do mesmo defeito: um numero
// velho com cara de numero fresco. A idade do dado, o relogio do cabecalho, os
// dois prazos, o instante da virada e o teto da limpeza — nenhum deles pode
// congelar quando o servidor cala, porque congelado nenhum deles PARECE
// congelado.
void andarSemAApi(uint32_t now, bool &redraw) {
    // Sem resposta nova ha muito tempo: o numero na tela precisa envelhecer
    // sozinho, senao ele finge estar fresco enquanto a rede esta fora.
    //
    // Este bloco JA teve um `staleSec == 0` na condicao, e ele congelava o aviso
    // em "SEM CONTATO HA 6s" para sempre. O 6 nao era a idade do dado: era o
    // limiar (pollMs * 3 = 6000 ms) gravado na unica vez que a condicao podia
    // ser verdadeira. Da segunda em diante `staleSec` ja era diferente de zero e
    // barrava a si mesmo, entao o numero parava enquanto a placa seguia viva —
    // com o laco a 170 voltas por 5 s. Um aviso que mente a idade e pior do que
    // nao ter aviso: ele fazia o contato perdido parecer recem-perdido, horas
    // depois, e mandava a investigacao atras de um travamento que nao existia.
    if (haveLast && (now - lastOkMs) > cfg.pollMs * 3) {
        const int idade = idadeBaseSeg + (int)((now - lastOkMs) / 1000);
        // So quando o SEGUNDO vira. Sem esta comparacao o redesenho aconteceria
        // a cada volta do laco, e na pagina do Clawd cada um custa ~64 ms.
        if (idade != staleSec) { staleSec = idade; redraw = true; }
    }

    // O relogio do cabecalho anda pelo contador DA PLACA, e nao pelo payload.
    //
    // Era este o defeito mais silencioso do painel: fechar o Claude Code parava
    // a hora. Nao esmaecia, nao avisava — ficava marcando o minuto em que a API
    // calou, com a mesma cara de um relogio certo. Agora o `clockDaApi` so vale
    // enquanto o SNTP nao sincronizou (ver src/hora.h).
    //
    // Uma vez por segundo, e nao a cada volta: montar um Clock sao tres
    // std::string, e o laco roda a 50 Hz.
    if (haveLast && (uint32_t)(now - ultimoRelogioMs) >= 1000) {
        ultimoRelogioMs = now;
        const Clock agora = hora::daTela(clockDaApi);
        // Redesenha na virada do MINUTO. O cabecalho so mostra hora e minuto: um
        // redesenho por segundo seria 59 quadros iguais por minuto, e na pagina
        // do Clawd cada um custa ~64 ms.
        if (agora.hm != last.clock.hm || agora.known != last.clock.known) {
            last.clock = agora;
            redraw = true;
        }

        // Os prazos das duas janelas tambem andam sozinhos.
        //
        // Eles vinham prontos da API ("3d06h") e o firmware so imprimia, entao
        // congelavam junto com ela — e congelavam numa forma que mente: com 39
        // minutos para a virada, "0d00h" se le como "acabou". Agora a conta e
        // daqui: o prazo cru menos a idade do dado, escrito na resolucao que o
        // numero pede (ver lib/metrics/relogio.h).
        //
        // A conta parte de `sessionDaApi`/`weekDaApi`, e nao de `last`: sem uma
        // copia crua, cada segundo descontaria a idade de novo sobre o valor ja
        // descontado, e o prazo desabaria.
        const std::string sess = prazoDaTela(sessionDaApi, staleSec);
        const std::string sem  = prazoDaTela(weekDaApi, staleSec);
        if (sess != last.session.resets || sem != last.week.resets) {
            last.session.resets = sess;
            last.week.resets    = sem;
            redraw = true;
        }
        // `resetsIn` acompanha porque ele nao e so o prazo: e dele que sai o
        // ritmo da barra e a hora absoluta do reset. Se so o texto envelhecesse,
        // a barra ficaria dizendo que a janela parou de correr.
        last.session.resetsIn = (int)prazoRestante(sessionDaApi, staleSec);
        last.week.resetsIn    = (int)prazoRestante(weekDaApi, staleSec);
        // E o INSTANTE da virada, que agora e DERIVADO aqui em vez de vir pronto
        // da API. Ele era o unico campo de tempo que nao andava sozinho: um
        // carimbo absoluto continua afirmando "7:20pm" depois das sete e vinte
        // (ver horaDaVirada em relogio.h).
        const long agoraL = hora::agoraLocal();
        const std::string atSess = horaDaVirada(sessionDaApi, staleSec, agoraL);
        const std::string atSem  = dataDaVirada(weekDaApi, staleSec, agoraL);
        if (atSess != last.session.at || atSem != last.week.at) {
            last.session.at = atSess;
            last.week.at    = atSem;
            redraw = true;
        }

        // A VIRADA vista pela propria placa, com o servidor fora.
        //
        // `detectarReset` compara dois polls, entao ele so existe enquanto ha
        // polls. Com a API muda o painel congelava sem saber que a cota tinha
        // voltado — e essa e justamente a noticia que interessa a quem esta
        // esperando poder trabalhar de novo.
        //
        // SO com dado velho: com a API viva quem avisa e ela, e os dois
        // detectores disparariam juntos a mesma tela (ver reset_watch.h).
        if (staleSec > 0) {
            if (const char *qual = virouSemApi(prazoWatch,
                                               prazoRestante(sessionDaApi, staleSec),
                                               prazoRestante(weekDaApi, staleSec))) {
                resetQual  = qual;
                resetAteMs = clawd::proximoReset() ? (now ? now : 1) + RESET_MS : 0;
                Serial.printf("clawd: janela %s virou pelo relogio da placa "
                              "-> tela de reset %s\n",
                              qual, resetAteMs ? "armada" : "SEM SPRITE");
            }
        } else {
            // Com a API viva o detector local fica so acompanhando, para que a
            // primeira volta sem contato ja tenha um valor anterior com que
            // comparar em vez de perder a borda.
            virouSemApi(prazoWatch, prazoRestante(sessionDaApi, 0),
                        prazoRestante(weekDaApi, 0));
        }
    }

    // A limpeza tem prazo TAMBEM aqui, e por isso a conta roda a cada volta e
    // nao so quando chega poll novo: o caso que ela resolve e o poll que parou
    // de chegar com o `cleaning` aceso, deixando a turma varrendo para sempre.
    if (haveLast) {
        const bool varre = varrendo(limpezaWatch, cleaningDaApi, now);
        if (varre != last.cleaning) {
            last.cleaning = varre;
            // `clawd::select` so roda quando chega poll novo — e o caso que este
            // teto resolve e justamente o poll que PAROU de chegar. Sem esta
            // chamada a turma seguiria varrendo com o `cleaning` ja apagado.
            clawd::select(last, true);
            redraw = true;
        }
    }
}

// O contador de turno de cada agente, pronto para exibir em `turnoS`.
//
// Recalculado a cada volta: extrapola entre polls (turnoSegundos, congelando
// no stale) e passa pela memoria que impede o numero de andar para tras no
// sincronismo (turnoMonotonico) — o serrote de "sobe seis, volta cinco" veio
// dos truncamentos desalinhados entre o state_age do servidor e o relogio da
// placa. O redraw so dispara quando um segundo VISIVEL muda, e so na tela que
// desenha o contador (a primeira, em pe).
std::vector<TurnoReg> turnoMem;

void atualizarTurnos(uint32_t now, bool &redraw) {
    if (!haveLast) return;

    // A poda acompanha o payload, nao a volta: e quando a lista pode mudar.
    static uint32_t podadoEm = 0;
    if (lastOkMs != podadoEm) {
        turnoPodar(turnoMem, last.agents);
        podadoEm = lastOkMs;
    }

    bool mudou = false;
    for (Agent &a : last.agents) {
        // So working e blocked tem turno CORRENTE. Nos demais o -1 entra e a
        // memoria devolve o ultimo working encerrado, que a UI pinta em cinza.
        const bool conta = a.state == AgentState::Working ||
                           a.state == AgentState::Blocked;
        const int cru  = conta ? turnoSegundos(a.stateAgeS, now - lastOkMs,
                                               staleSec > 0)
                               : -1;
        const int novo = turnoMonotonico(turnoMem, a.id, a.state, cru);
        if (novo != a.turnoS) { a.turnoS = novo; mudou = true; }
    }
    // As duas primeiras paginas em pe mostram o cronometro: a tela nova e a
    // principal desenham a MESMA lista de cartoes.
    if (mudou && display::retrato() && (page == 0 || page == 1)) redraw = true;
}
// O nivel do Clawd: o tempo de convivio, a trava de maximo, e o que vai
// para o cartao e para a NVS.
void contarConvivio(uint32_t now, bool &redraw) {
    // Tempo de tela ligada EM CONTATO. Nao e uptime: com a API fora o relogio
    // para, porque e isso que "se comunicando com o servidor" quer dizer. E o
    // unico dos tres contadores do nivel que so a placa sabe — turnos e custo
    // vem da API, que ja os tem inteiros.
    //
    // Medido por diferenca de instantes e nao somando um intervalo fixo por
    // volta: assim uma volta lenta do laco nao inventa nem perde segundo. O
    // resto abaixo de um segundo fica guardado em `contatoDesdeMs` para a
    // proxima volta, senao a fracao seria descartada 50 vezes por segundo e o
    // contador andaria mais devagar do que o relogio.
    const bool emContato = haveLast && staleSec == 0;
    if (emContato) {
        if (!contatoDesdeMs) contatoDesdeMs = now;
        const uint32_t decorrido = (now - contatoDesdeMs) / 1000;
        if (decorrido) {
            nivelEstado.contatoS += decorrido;
            contatoDesdeMs += decorrido * 1000;
        }
    } else {
        contatoDesdeMs = 0;
    }

    // A trava de nivel maximo. Calculada AQUI e nao no desenho: o desenho so
    // roda com a quarta pagina visivel, e o nivel tem que ficar registrado
    // mesmo que ninguem nunca abra aquela tela.
    if (haveLast && last.vitalicio.known) {
        int n = nivel::calcular(last.vitalicio.turnos,
                                last.vitalicio.costUsd,
                                nivelEstado.contatoS / 3600.0f);
        if (n > nivelEstado.nivelMax) {
            nivelEstado.nivelMax = n;
            contatoSalvo = 0;          // forca a proxima gravacao periodica
        }
        if (n < nivelEstado.nivelMax) n = nivelEstado.nivelMax;

        // O XP ganho HOJE. A marca da virada mora no cartao junto do resto, e a
        // data vem da API — a placa nao tem relogio de bateria nem fuso, entao
        // quem sabe que dia e hoje e ela, como no resto do painel.
        const float xpAgora = nivel::xp(last.vitalicio.turnos,
                                        last.vitalicio.costUsd,
                                        nivelEstado.contatoS / 3600.0f);
        if (nivel::virada(nivelEstado, xpAgora, last.clock.date.c_str(),
                          xpDoDia)) {
            contatoSalvo = 0;      // marca nova: forca a proxima gravacao
            redraw = true;         // o numero do dia mudou na tela
        }
    }

    // Grava a cada 60 s, e SO quando mudou. O cartao nao precisa de escrita a
    // 50 Hz, e desgastar celula para regravar o mesmo numero seria trabalho
    // puro. Perder ate 60 s de convivio num corte de energia e barato; perder o
    // arquivo por escrever demais nao seria.
    if (now - salvoEmMs > 60000) {
        salvoEmMs = now;
        if (nivelEstado.contatoS != contatoSalvo) {
            if (nivel::salvar(nivelEstado)) contatoSalvo = nivelEstado.contatoS;
        }
    }

    // O retrato para o proximo boot.
    //
    // Fora do bloco de 60 s acima porque a PRIMEIRA gravacao nao pode esperar um
    // minuto: uma placa que liga, pega um /status bom e ve o PC desligar aos 40 s
    // nao teria nada guardado — e esse e exatamente o caso que o retrato existe
    // para cobrir.
    //
    // Depois da primeira, uma a cada CINCO minutos. O retrato descreve um
    // passado que vai ser lido horas depois — cinco minutos de defasagem nele
    // nao mudam nenhuma decisao de quem olha o painel, e a cadencia de um minuto
    // seriam 1440 reescritas por dia de quase sempre o mesmo texto.
    //
    // Cinco minutos e nao "so quando mudou": o carimbo `em` muda a cada
    // gravacao por construcao, entao comparar o texto exigiria compara-lo
    // ignorando um campo — codigo que sabe a ordem do JSON para economizar uma
    // escrita de algumas centenas de bytes.
    //
    // So com dado FRESCO. Regravar um retrato ja velho faria o carimbo mentir a
    // idade dele, que e a unica coisa que este retrato precisa acertar.
    if (haveLast && staleSec == 0 && hora::sincronizada()
        && (!cacheSalvoMs || (now - cacheSalvoMs) > 5UL * 60UL * 1000UL)) {
        const std::string txt = serializarCache(last, hora::agoraLocal());
        if (!txt.empty() && retrato::guardar(txt))
            cacheSalvoMs = now ? now : 1;
    }

    // O piso do relogio, na NVS. Irmao do cache acima e diferente dele em duas
    // coisas: nao depende do cartao (que ja travou duas vezes nesta placa) nem
    // de haver status bom — basta a placa saber que horas sao.
    //
    // Meia hora, e nao cinco minutos: a NVS tem vida finita de escrita e o piso
    // e um limite de sanidade, nao um relogio. Trinta minutos de defasagem nele
    // nao mudam nenhuma decisao (ver hora.h).
    static uint32_t pisoSalvoMs = 0;
    if (hora::sincronizada()
        && (!pisoSalvoMs || (now - pisoSalvoMs) > 30UL * 60UL * 1000UL)) {
        hora::guardarPiso();
        pisoSalvoMs = now ? now : 1;
    }
}

// O painel de ajustes esquecido aberto, e a tela da noite.
void vigiarModos(uint32_t now, bool &redraw) {
    // Prazo vencido vira 0 na hora: a comparacao com sinal so vale ate ~24,9
    // dias, e um prazo esquecido voltaria a parecer futuro (ver prazoVivo).
    silencioAte = ajustes::prazoVivo(silencioAte, now);
    acordadaAte = ajustes::prazoVivo(acordadaAte, now);

    if (ajustesAbertos && (now - ultimoGestoMs) >= PAINEL_MS) {
        fecharAjustes();
        redraw = true;
    }

    // A noite e decidida a cada volta, e nao so na virada do minuto: acordar
    // e voltar a dormir dependem de um prazo em millis. A conta e barata — o
    // relogio da placa e uma soma, e a janela e pura (ver lib/ajustes).
    // Sessao aberta segura o painel aceso: a mesma regra que poe o Clawd para
    // dormir (carregarOuSoltarOffline), sem o offline manual.
    const bool escura = ajustes::telaDeNoite(escolhas.noite, hora::agoraLocal(),
                                             ajustes::noPrazo(acordadaAte, now),
                                             servidorFora(now) || semSessao(last));
    if (escura != noite) {
        aplicarNoite(escura);
        redraw = true;
    }
}

// A tarefa de rede travou? A placa reinicia.
void vigiarTarefaDeRede(uint32_t now) {
    // Tarefa de rede travada: reinicia a placa. Ela e quem faz a requisicao,
    // entao nao ha como destrava-la daqui — sem isto o painel fica horas com
    // dado velho, que foi o estado em que ele foi encontrado.
    //
    // A condicao e VOLTA NAO COMPLETADA, e nao "sem resposta boa". Sao coisas
    // diferentes: com a API fora ou o Wi-Fi caido, fetchOnce devolve erro na
    // hora e o contador SOBE. Congelado, ele so pode significar bloqueio dentro
    // da requisicao. Por isso uma API legitimamente fora nao vira laco de boot:
    // ali o painel continua de pe, esmaecido, com a idade crescendo.
    //
    // 60 s com poll de 2 s sao 30 voltas perdidas, e o pior caso legitimo de
    // uma volta e de poucos segundos (connect 3 s + leitura 3 s).
    static uint32_t ciclosVistos  = 0;
    static uint32_t ciclosMudouMs = 0;
    const uint32_t ciclosAgora = net::cycles();
    if (ciclosAgora != ciclosVistos) {
        ciclosVistos  = ciclosAgora;
        ciclosMudouMs = now;
    } else if (ciclosMudouMs && (now - ciclosMudouMs) > 60000) {
        Serial.printf("rede travada ha %lums na volta %lu — reiniciando\n",
                      (unsigned long)(now - ciclosMudouMs),
                      (unsigned long)ciclosAgora);
        // delay e nao flush: com setTxTimeoutMs(0) a escrita nao espera, e
        // flush() sem ninguem lendo do outro lado e justamente o bloqueio que
        // aquela configuracao existe para evitar.
        delay(50);
        ESP.restart();
    }
}
// A animacao do Clawd, com dois custos bem diferentes e por isso dois caminhos:
//
//   paginas 3 e 4  o bicho grande ocupa x~150..330, FORA da faixa esquerda que
//                  o flush de prefixo alcanca. Cada quadro custa um redesenho
//                  de tela inteira, ~64 ms.
//   rodape         a turma mora em x=14..200, dentro da faixa. Cada quadro
//                  custa ~21 ms (ver display::flushPrefix), e clawd::tick
//                  limita a no maximo um envio a cada 100 ms.
//
// O DEDO TEM PRIORIDADE, mas so onde o quadro e caro. Durante um redesenho de
// 64 ms o toque nao e lido, e um swipe precisa de varias amostras seguidas para
// ser classificado — gestos rapidos se perdiam inteiros dentro de um quadro. Por
// isso as paginas caras congelam enquanto ha dedo na tela. O rodape nao precisa
// disso: a 9 ms o gesto atravessa sem sentir, e congelar o selo durante o swipe
// seria visivel a toa.
void animarClawd(uint32_t now, bool dedoNaTela, bool &redraw) {
    static uint32_t ultimoToqueMs = 0;
    if (dedoNaTela) ultimoToqueMs = now;
    const bool mexendo = ultimoToqueMs && (now - ultimoToqueMs) < 600;

    // `!modoTerminal`: la a tela e do agente, e um quadro de animacao do rodape
    // escreveria o selo por cima do texto. Os contadores param junto, e isso nao
    // se ve — voltar do terminal cai no quadro em que a animacao estava.
    //
    // A NOITE e o PAINEL DE AJUSTES param tudo pela mesma razao: os
    // redesenhos parciais daqui (o nome digitando, a turma, a danca do reset)
    // pintam direto no canvas, e pintariam por cima da tela preta ou do painel.
    // Os quadros inteiros que a animacao pede tambem param — a noite nao anima
    // nada, e com o painel aberto a pagina esta esmaecida por baixo dele.
    if (redraw || !haveLast || modoTerminal || noite || ajustesAbertos ||
        modoQuadro) return;

    // Nas paginas 3 e 4 o bicho ocupa a tela e o quadro custa um redesenho
    // inteiro (~64 ms), que cega o toque — por isso a animacao para
    // enquanto ha dedo na tela. No rodape um quadro custa ~11-21 ms com o
    // flush de prefixo, ate 30 vezes por segundo (ver ENVIO_MIN_MS em
    // clawd.cpp): parar seria visivel e nao compraria responsividade nenhuma.
    // O bicho do cabecalho troca a cada dez minutos, e a troca LE DO CARTAO.
    // Nunca com o dedo na tela: o engasgo da leitura engoliria o gesto, e
    // dez minutos de espera nao tem pressa nenhuma para insistir agora.
    if (clawd::tickIconeCabecalho(now, !mexendo)) redraw = true;

    // As paginas de bicho grande (Clawd e nivel), nas duas orientacoes.
    const bool emPe = display::retrato();
    const bool caro = paginaDeBicho(page);
    if (!(caro && mexendo)) {
        // `clawd::tick` avanca o selo, o trio e o bicho do cabecalho. Roda
        // em TODA pagina, inclusive onde eles nao aparecem: congelar o que
        // esta escondido faria a animacao saltar ao trocar de pagina.
        const bool avancouFaixa = clawd::tick(now);
        // Conta quantas vezes por segundo a fileira REALMENTE sai para a
        // tela — nao quantas vezes o arquivo pede, nem quantas a volta do
        // laco permitiria. E o numero que faltava para depurar "esta lento":
        // frame_ms e delay do laco sao teto de dois lados diferentes, e so
        // este aqui diz o que de fato chegou no painel. Lido e zerado a cada
        // 5 s pelo `pulso` (ver enviosFaixaJanela()).
        if (avancouFaixa) g_enviosFaixa++;
        // O nome da tela nova digita no proprio relogio. Anda sempre, pela
        // mesma regra dos contadores da turma; onde ele vira quadro, quem diz
        // e `quadroDeAnimacao`.
        const bool avancouNome = ui::tickNome(now);

        // A saida da tela do Cartman pede a tela inteira de volta, e pede
        // ANTES de qualquer redesenho parcial deste ciclo.
        if (page != 4 && resetAcabouAgora(now)) redraw = true;

        // O que este passo repinta: a MESMA regra para toda pagina, tela e
        // orientacao, e ela mora em lib/gesture, com teste (ver
        // quadroDeAnimacao). O quadro barato e o mesmo em todas (ver
        // ui::redrawAnimacao): em pe a turma esta SEMPRE no topo, e a faixa
        // barata do flush a alcanca por ~11 ms; deitado o nome e a turma saem
        // num envio de colunas.
        //
        // Na tela do RESET o quadro barato nao roda: os 50 mil pixels que ele
        // enviaria ja vao dentro do prefixo do `redrawReset`, e o bicho do
        // cabecalho e desenhado la — pagar um envio proprio seria tirar 6 ms
        // de um orcamento de 70.
        if (!redraw) {
            CenaAnimacao cena;
            cena.emPe         = emPe;
            cena.page         = page;
            cena.telaBicho    = telaTokenAtiva() || clawdDorme(now);
            cena.reset        = telaResetAtiva(now);
            cena.avancouFaixa = avancouFaixa;
            cena.avancouNome  = avancouNome;
            // A luz do palco estica o envio: com o dedo na tela ela espera.
            cena.palcoNaTela  = !modoFila && !last.bloqueio.known && !mexendo;
            const QuadroAnimacao q = quadroDeAnimacao(cena);
            if (q.inteiro)      redraw = true;
            else if (q.parcial) ui::redrawAnimacao(last, staleSec, q);
        }

        if (page == 4) {
            // A PAGINA DO NIVEL nao anima mais NADA alem do nome deitado (o
            // quadro acima), e por isso este ramo esta vazio de proposito.
            //
            // Ela animava o bicho do nivel e o fundo — as duas coisas que a
            // pagina existia para mostrar —, e os dois sairam com os
            // sprites que nao cabem na particao de flash. O que sobrou e
            // texto e uma barra, que so mudam quando chega status novo.
            //
            // O mago e o bicho do clima continuam parados aqui pela razao
            // de sempre: cada quadro deles custaria um flush de tela
            // INTEIRA para mexer um enfeite de canto.
        } else {
            // O bicho do CLIMA e caso a parte, e caro. Ele vive no
            // cabecalho, fora da faixa do flush de prefixo, entao
            // `redrawAnimacao` nao o alcanca: so um redesenho INTEIRO o
            // mostra.
            //
            // Em pe ele nao esta na tela (o cabecalho la e so o bicho e a
            // hora), e um quadro de algo invisivel custaria os mesmos 48 ms
            // do flush inteiro — pagos por nada, seis vezes por segundo.
            // Em pe o clima so aparece na P2 — que e cara e ja redesenha
            // por conta do bicho grande, entao o tick so precisa avancar o
            // quadro.
            if ((!emPe || page == 3) && clawd::tickClima(now))
                redraw = true;
            // O Token da tela de limite: 900 ms por pose, e cada pose e um
            // flush inteiro — ~48 ms a cada 900, so enquanto a tela dele
            // esta no ar.
            if (telaTokenAtiva() && clawd::tickToken(now)) redraw = true;
            // O bicho da tela de servidor fora anima na mesma cadencia: e o
            // mesmo arquivo, com outra camisa. Sem isto ele ficaria parado
            // na tela, o que se le como painel travado — justamente o que
            // esta tela existe para desmentir.
            if (clawdDorme(now) && clawd::tickOffline(now))
                redraw = true;
            // A tela de reset e curta, mas o bicho dela dança: 12 quadros a
            // 150 ms no Cartman, 10 a 165 no Kenny. Cada quadro repinta SO
            // a caixa dele e envia um prefixo — o desenho completo gastaria
            // quase metade do intervalo so em limpar e enviar a tela
            // inteira (ver ui::redrawReset).
            //
            // `!redraw` por ultimo de proposito: o tick precisa avancar o
            // quadro mesmo quando a volta ja vai redesenhar tudo, senao a
            // danca engasga justamente quando chega status novo.
            if (telaResetAtiva(now) && clawd::tickReset(now) && !redraw)
                ui::redrawReset();
        }
    }
}
// O sprite do Clawd dormindo entra e sai com o estado.
//
// Ele nao mora na PSRAM o dia inteiro (ver clawd.h): tanto a queda da API quanto
// o intervalo sem sessao sao eventos de ESPERA, e a leitura do cartao cabe
// dentro deles. Voltar a ter contato (ou sessao) devolve a memoria e rearma
// tudo — inclusive a tentativa de leitura, para um arquivo que chegou pelo ar
// depois do boot entrar na proxima vez sem reboot.
void carregarOuSoltarOffline(uint32_t now, bool &redraw) {
    const bool dorme = servidorFora(now) || semSessao(last) || offlineManual;

    if (dorme && haveLast && !offlineDispensado) {
        if (!offlineCarregado && !offlineFalhou) {
            offlineCarregado = clawd::carregarOffline();
            offlineFalhou    = !offlineCarregado;
            if (offlineCarregado) redraw = true;
        }
        return;
    }

    if (!dorme) {
        if (offlineCarregado) { clawd::soltarOffline(); redraw = true; }
        offlineCarregado  = false;
        offlineFalhou     = false;
        offlineDispensado = false;
    }
}

// A tela, quando ha o que redesenhar.
void desenhar(uint32_t now, bool redraw) {
    // O quadro se desenha sozinho (descanso::tick); nada do painel pinta por cima.
    if (modoQuadro) return;
    // A tela do terminal chega pela mesma tarefa de rede, em outra requisicao.
    if (modoTerminal) {
        TerminalTela nova;
        if (net::takeTerminal(nova)) { termTela = nova; redraw = true; }
        // Nao depende de `haveLast`: a tela do terminal se sustenta sozinha, e
        // ficar preso na mensagem de boot por causa do /status seria esconder
        // justamente o que se abriu para ler.
        if (redraw)
            ui::drawTerminal(termTela.linhas, termTitulo.c_str(),
                             termTela.travado);
        return;
    }

    if (!redraw || !haveLast) return;
    if (ajustesAbertos) ui::valoresAjustes(valoresDoPainel(now));
    ui::drawStatus(last, page, selectedId, staleSec, armadoMs != 0,
                   nivelEstado, xpDoDia, opcaoArmada, telaTokenAtiva(),
                   telaResetAtiva(now) ? resetQual : nullptr,
                   clawdDorme(now));
}

// O PULSO — contrato de diagnostico desta placa, e nao codigo temporario.
//
// A skill `esp32-flash` grava e depois LE esta linha para separar "gravou" de
// "gravou e esta funcionando": `wifi=1 http=200` na ultima linha da janela e o
// veredito dela. Apagar este printf faz a skill reprovar placa saudavel, e o
// defeito aparece longe daqui.
//
// Ele nasceu temporario, cacando um congelamento com "SEM CONTATO HA 6s", e
// ficou porque provou seu valor na primeira hora de vida.
//
// Este pulso ja derrubou a primeira teoria, que estava escrita aqui: que
// contador parado significava LACO parado. Medido na placa no estado morto, com
// 2h39 de uptime, o laco rodava a ~170 voltas por 5 s e a serial falava. O
// contador parava por um `staleSec == 0` na condicao que o envelhecia (ja
// corrigido), e nao por travamento nenhum.
//
// O que sobra e a tarefa de rede parar de entregar resultado. `ciclos` e `fetch`
// existem para dizer se ela esta bloqueada na requisicao ou viva e falhando —
// `http` sozinho nao serve, porque so e escrito dentro dela.
//
// Serial.printf nao bloqueia (setTxTimeoutMs(0) no setup), entao imprimir com o
// monitor fechado e seguro — foi essa exata armadilha que causou um travamento
// de 4 s numa investigacao anterior.
void pulso(uint32_t now) {
    static uint32_t ultimoPulso = 0;
    static uint32_t voltas = 0;
    voltas++;
    if (now - ultimoPulso >= 5000) {
        uint32_t falhasToque = 0;
        const uint32_t maiorFalhaToque = filtroToque.colherMaiorFalha(falhasToque);
        Serial.printf("pulso t=%lus voltas=%lu envFaixa=%lu/5s wifi=%d rssi=%d http=%d/%dms "
                      "motivo=%s "
                      "ciclos=%lu fetch=%lums contato=%lus "
                      "spr(clima=%d) "
                      "cap=%lu/%d "
                      "heap=%u min=%u psram=%u stale=%d pg=%d "
                      "toque=%lu/%lums\n",
                      (unsigned long)(now / 1000), (unsigned long)voltas,
                      (unsigned long)enviosFaixaJanela(),
                      (int)net::connected(), net::rssi(), net::lastHttpCode(),
                      // A DURACAO ao lado do codigo: os dois juntos e que
                      // separam "a porta esta fechada" (resposta em
                      // milissegundos) de "a maquina nao existe" (o timeout de
                      // conexao inteiro). E o `motivo` e a conclusao dos dois,
                      // exatamente como ela chega ao rodape.
                      net::lastFetchDurMs(),
                      motivoDaFalha(net::lastHttpCode(), net::lastFetchDurMs(),
                                    net::connected()),
                      (unsigned long)net::cycles(),
                      (unsigned long)net::sinceLastFetchMs(),
                      (unsigned long)nivelEstado.contatoS,
                      // Sprite que nao carrega falha em SILENCIO — a mensagem
                      // de erro sai uma vez so, no primeiro desenho, e quem
                      // abre o monitor depois disso nunca a ve. Aqui o estado
                      // fica visivel o tempo todo.
                      clawd::climaW() ? 1 : 0,
                      // Fotos pedidas / codigo da ultima. 200 = a foto chegou
                      // no PC; -2000 = nao ha 300 KB contiguos de PSRAM;
                      // -2001 = o canvas nao devolveu o quadro. Sem isto, a
                      // captura que falha e a que ninguem pediu sao a mesma
                      // coisa vista daqui.
                      (unsigned long)net::capturasPedidas(),
                      net::lastCapturaCode(),
                      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
                      (unsigned)ESP.getFreePsram(), staleSec, page,
                      // As falhas do sensor que o filtro cobriu na janela, e a
                      // maior delas: e o numero que diz se o limiar de soltura
                      // (FiltroDeSoltura) esta certo para esta placa.
                      (unsigned long)falhasToque, (unsigned long)maiorFalhaToque);
        ultimoPulso = now;
        voltas = 0;
    }
}

// A foto da tela, quando alguem pede.
//
// Aqui, e nao na tarefa de rede: o framebuffer pertence ao laco. Copiado do
// outro nucleo, ele viria pela metade num redesenho em andamento — fundo ja
// limpo, texto ainda nao escrito — e a foto mostraria uma tela que nunca
// existiu. No ponto em que esta funcao e chamada o quadro esta inteiro por
// construcao, sem trava.
//
// O que ESTA no quadro e o instante em que ele foi tirado, inclusive um bicho
// no meio do pulo. Isso e desejado: e justamente o que uma descricao em texto
// nao consegue transmitir.
void atenderCaptura() {
    long capId = 0;
    int  capOrigem = 0;
    if (!net::capturaPedida(capId, capOrigem)) return;

    size_t bytes = 0;
    uint8_t *buf = net::capturaBuffer(bytes);
    if (!buf) return;

    if (display::copiarQuadro(buf, bytes))
        net::enviarCaptura(capId, capOrigem, display::retrato());
    else
        net::falhaCaptura();
}

// Arquivo novo baixado para o cartao? Quem grava e o LACO, e nao a tarefa de
// rede: o SD e deste nucleo — os sprites saem dele no meio do desenho — e duas
// tarefas dentro do mesmo FatFS e uma aposta que ninguem cobre. A gravacao
// segura o desenho por ~1-2 s, o que num fluxo de manutencao e preco justo;
// quem confirma e reinicia e a rede, DEPOIS de avisar a API.
void gravarArquivoBaixado() {
    std::string caminho;
    const uint8_t *buf = nullptr;
    size_t bytes = 0;
    bool reiniciar = false;
    if (!net::atualizacaoPronta(caminho, buf, bytes, reiniciar)) return;

    const bool ok = storage::writeBufferAtomic(caminho.c_str(), buf, bytes);
    Serial.printf("upd: %s %s (%u bytes)\n", ok ? "gravado" : "FALHOU",
                  caminho.c_str(), (unsigned)bytes);
    net::confirmarAtualizacao(ok);
}

}  // namespace
