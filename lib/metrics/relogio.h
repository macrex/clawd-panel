#pragma once
#include <ctime>
#include <string>
#include "status.h"

// O tempo visto pela PLACA, e nao pelo servidor.
//
// Ate aqui as duas perguntas de tempo do painel — "que horas sao" e "quanto
// falta para a janela virar" — eram respondidas pela API: ela mandava
// `clock.hm` pronto e `week_resets_dh` pronto, e o firmware so imprimia. Isso
// tinha uma consequencia que so aparecia quando o servidor calava: os dois
// numeros CONGELAVAM. Fechar o Claude Code parava o relogio do painel, o que
// nao e um dado velho — e um relogio errado, que e pior, porque ele nao parece
// velho.
//
// O que mora aqui e so a aritmetica, e ela e pura de proposito: e o unico jeito
// de ter teste. A leitura do relogio do sistema (SNTP) e a configuracao de fuso
// ficam do lado da placa, em src/hora.cpp.

// Epoch abaixo do qual a placa nao sabe que dia e. Um ESP32 sem sincronia liga
// em 1970, e um cabecalho anunciando "01/01 QUI" com a mesma confianca de
// sempre e uma mentira silenciosa. 2020-01-01 e folgado o bastante para nunca
// rejeitar uma hora real e apertado o bastante para pegar qualquer resquicio de
// boot.
const long EPOCH_MINIMO = 1577836800L;

// Um carimbo de tempo vindo de fora merece ser obedecido?
//
// Duas perguntas numa. A primeira e a de sempre: um epoch anterior a
// EPOCH_MINIMO e uma placa (ou uma API) que nao sabe que dia e.
//
// A segunda so passou a existir com o piso guardado na NVS. O tempo nao anda
// para tras, entao um carimbo ANTERIOR ao ultimo instante que esta placa ja viu
// e um erro de quem mandou — o servidor com relogio desacertado, o payload
// corrompido, o SNTP respondido por um cache mentiroso. Antes disso, qualquer
// numero acima de 2020 era aceito sem discussao.
//
// `piso <= 0` significa que nao ha piso (primeiro boot, NVS limpa), e ai so a
// primeira pergunta vale.
bool epochAceitavel(long candidato, long piso);

// Epoch LOCAL (fuso ja aplicado) -> os tres textos do cabecalho.
//
// `known` falso quando o epoch e anterior a EPOCH_MINIMO, e ai os campos ficam
// vazios: o cabecalho ja sabe esconder a linha nesse caso, porque ele fazia isso
// quando a API antiga nao mandava o bloco.
Clock relogioDe(long epochLocal);

// Epoch LOCAL -> calendario (gmtime: o fuso ja foi aplicado por quem chamou).
// Falso quando a placa nao sabe que dia e.
bool calendarioDe(long epochLocal, struct tm &tm);

// E tempo de Natal no painel? De 1o de dezembro a 6 de janeiro, o dia de Reis, pela
// data que esta no cabecalho. Falso quando a placa nao sabe que dia e.
bool ehNatal(const Clock &c);

// A virada: 31 de dezembro e 1o de janeiro.
bool ehAnoNovo(const Clock &c);

// A hora daqui a `segundos`, a partir do relogio do cabecalho, em 24h e
// arredondada a cinco minutos: "21:35h", ou "21h" na hora cheia. Vazio quando
// o relogio nao e conhecido. E a hora do instante do reset e da previsao.
std::string horaDaquiA(const Clock &c, long segundos);

// O dia da semana daqui a `segundos`, em tres letras e so a primeira maiuscula
// ("Sex") — a grafia do instante da semana. Vazio quando o relogio nao e
// conhecido. Sai da MESMA conta de `horaDaquiA`: sem isso uma previsao para
// 23:58 sairia como "0h" com o dia de ontem.
std::string diaDaquiA(const Clock &c, long segundos);

// Segundos -> "3d06h", "4h54m", "39m", "<1m" ou "agora".
//
// A resolucao acompanha o numero, e essa e a correcao: a API formatava a semana
// SEMPRE em dias e horas, entao os ultimos 59 minutos de uma janela de 7 dias
// eram exibidos como "0d00h" — que qualquer um le como "acabou". As duas formas
// de cima sao identicas as da API (fmt_dh, fmt_hm) para a tela nao mudar de
// cara onde ela ja estava certa.
std::string prazoTexto(long segundos);

// Quanto falta AGORA, descontando a idade do dado.
//
// `idadeSeg` e ha quantos segundos este Status foi lido — zero com a rede boa,
// e o tempo desde o ultimo contato quando ela nao esta. Sem este desconto, um
// painel offline mostra o prazo do instante em que perdeu contato ate alguem
// reiniciar a placa.
//
// Nunca devolve negativo: quem le so precisa saber que venceu, e o prazo da
// janela seguinte a placa nao tem como saber sozinha — quem carimba e a API.
long prazoRestante(const Metric &m, long idadeSeg);

// O texto que vai para a TELA, com os dois "nao sei" ja resolvidos.
//
// Existe para o desenho nao ter que distinguir os dois zeros que prazoRestante
// devolve: "a janela venceu" e "nunca houve prazo" sao a mesma conta e recados
// opostos. Sem prazo nenhum a tela mostra o travessao que ela ja mostrava.
std::string prazoDaTela(const Metric &m, long idadeSeg);

// ---- O INSTANTE da virada, derivado aqui ----
//
// Ele vinha pronto da API ("7:20pm", "01/08/2026 (Sabado)") pelo motivo que o
// proprio servidor escrevia no codigo: "a conversao acontece aqui porque a placa
// nao tem relogio nem fuso". Ela tem os dois desde a leva do relogio — SNTP no
// boot e o fuso do config.json.
//
// Vir pronto tinha um preco que so aparecia com o servidor fora: um carimbo
// absoluto NAO envelhece sozinho. Ele continuava afirmando "7:20pm" depois das
// sete e vinte, com a mesma cara de dado fresco, enquanto o prazo ao lado ja
// tinha aprendido a andar. No retrato do cartao era pior — lido dias depois, com
// o prazo recalculado para zero e o texto intacto.
//
// Derivado, ele acompanha: some quando a janela vira, volta quando a janela
// nova e carimbada, e nao depende de a API estar respondendo.
//
// As tres devolvem VAZIO quando nao ha o que afirmar — janela vencida, prazo
// nenhum, ou placa sem hora. As telas que desenham o instante ja escondem a
// linha nesse caso: elas faziam isso para a API antiga, que nao mandava o campo.

// Epoch LOCAL -> "7:20pm".
//
// O -1s NAO e ajuste de fuso nem arredondamento: o que se mostra e o ULTIMO
// MINUTO EM QUE A JANELA AINDA VALE, que e a convencao do `/cost`. Os carimbos
// chegam redondos (15:10:00), entao a janela que vira as 15:10 em ponto vale ate
// 15:09:59 — o terminal escreve "Resets 3:09pm", e o painel escrevendo "3:10pm"
// ao lado dele le como conta errada. Carimbo quebrado formata igual com ou sem.
std::string instanteDe(long epochLocal);

// Epoch LOCAL -> "01/08/2026 (Sabado)".
//
// O dia da semana vai junto de proposito: "01/08" sozinho obriga a consultar um
// calendario para saber se o limite volta antes ou depois do fim de semana.
std::string dataDe(long epochLocal);

// A HORA em que a janela de 5h vira, pronta para a tela.
//
// `agoraLocal` e o relogio da placa com o fuso ja aplicado (hora::agoraLocal()),
// e zero quando ela ainda nao sabe que horas sao.
std::string horaDaVirada(const Metric &m, long idadeSeg, long agoraLocal);

// A DATA em que a janela de 7 dias vira. Mesma regra da hora.
std::string dataDaVirada(const Metric &m, long idadeSeg, long agoraLocal);
