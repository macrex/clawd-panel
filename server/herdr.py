#!/usr/bin/env python3
"""Le o estado dos agentes do herdr-core, o multiplexador de terminal.

POR QUE ISTO EXISTE
O painel so enxergava o que o Claude Code publica, e o estado dependia de um
hook disparar. O herdr-core (`hc`) recebe o estado de cada agente pelo proprio
terminal dele, entao resolve os dois limites de uma vez: ve o Pi e as outras
CLIs, e nao tem furo quando um hook nao dispara.

NAO E O `herdr` ANTIGO
O multiplexador anterior (`herdr agent list`) continua instalado e sem servidor.
Enquanto este modulo perguntava a ele, o painel ficou sem os agentes do Pi.

DOIS CAMINHOS
A LISTA vem direto do soquete, uma pergunta a cada 2 s: 6 ms medidos, contra 70
da CLI, e a CLI ainda LIGARIA o nucleo que voce desligou. Ler a tela e escrever
nela passam pela CLI, que traz prazo e a espera pelo rascunho de quem digita.
"""

import json
import os
import shutil
import socket
import subprocess
import threading
import time

CONSULTA_S = 2.0          # mesmo ritmo com que o ESP consulta /status
TIMEOUT_S = 2.0           # nunca esperar mais de um ciclo

# Quao velho um retrato pode ficar antes de `snapshot()` deixar de confiar
# nele. 3x CONSULTA_S e nao 1x: da folga para UMA consulta lenta (perto do
# proprio TIMEOUT_S) sem que o retrato pisque online/offline a toa, mas sem
# deixar dado morto passar por vivo por muito tempo. Existe por causa de
# `_laco`: se a thread morrer depois de uma consulta boa, `_retrato["ts"]` para
# de andar e, sem esta guarda, `online` ficaria True para sempre — e `fundir`
# passaria a sobrepor a nossa maquina de estados com um retrato imovel (uma
# sessao que virasse `blocked` de verdade mostraria `idle` indefinidamente).
RETRATO_MAX_IDADE_S = 3 * CONSULTA_S

# Sem isto, cada consulta pisca uma janela de console — a API roda sob
# pythonw.exe, sem console proprio, e um flash a cada 2 segundos seria
# insuportavel. Zero em qualquer plataforma que nao seja Windows.
SEM_JANELA = 0x08000000 if os.name == "nt" else 0

_retrato = {"online": False, "agents": [], "ts": 0.0}
_lock = threading.Lock()

# Instalacao padrao. Só e consultada depois do PATH.
CAMINHOS_PADRAO = (
    os.path.join(os.environ.get("LOCALAPPDATA", ""),
                 "Programs", "herdr-core", "herdr-core.exe"),
    os.path.expanduser("~/.local/bin/herdr-core"),
)

# Onde o nucleo escuta. O herdr-core poe a variavel em todo terminal dele; a API
# sobe no logon, fora de um, e usa o nome da sessao padrao.
SOQUETE = os.environ.get("HC_TERMINAL_SOCKET") or (
    rf"\\.\pipe\herdr-core-{os.environ.get('USERNAME', '')}-default.sock"
    if os.name == "nt" else
    os.path.expanduser("~/.local/state/herdr-core/default/default.sock"))


def achar_binario():
    """O executavel do herdr-core, ou None quando ele nao esta instalado.

    None nao e erro: a API funciona exatamente como antes sem o herdr.
    """
    p = shutil.which("herdr-core")
    if p:
        return p
    for c in CAMINHOS_PADRAO:
        if os.path.isfile(c):
            return c
    return None


def repo_de(cwd):
    """Ultimo componente do caminho, nos dois separadores.

    O herdr devolve o cwd do terminal; a nossa statusline, o nome do repo. Um
    `basename` aproxima os dois o bastante para a mesma coluna da tela.
    """
    if not cwd:
        return ""
    s = str(cwd).replace("\\", "/").rstrip("/")
    return s.rsplit("/", 1)[-1] if "/" in s else s


def parse_agentes(saida):
    """Le a resposta do `terminal.list`. None quando nao deu para saber.

    None e [] sao coisas diferentes de proposito: [] significa "o herdr esta no
    ar e nao ha agente nenhum". Tratar formato estranho como [] esvaziaria o
    painel.
    """
    try:
        terminais = json.loads(saida)["result"]["terminals"]
    except (ValueError, TypeError, KeyError):
        return None
    if not isinstance(terminais, list):
        return None

    fora = []
    for t in terminais:
        # Terminal sem agente (um shell, um servidor) nao fala de estado.
        status = t.get("status") if isinstance(t, dict) else None
        if not isinstance(status, dict):
            continue
        pane, estado = t.get("address"), status.get("state")
        if not isinstance(pane, str) or not isinstance(estado, str):
            continue
        agente = str(status.get("app") or "")
        if agente == "claude-code":
            agente = "claude"
        # "mac/t3": terminal de outra maquina. O Claude de la ja chega pela API
        # de la, e a placa mostraria o mesmo agente duas vezes.
        if "/" in pane and agente == "claude":
            continue
        # `done` dura ate o turno seguinte. O aplicativo do herdr anota o numero
        # do turno que voce ja viu, e visto ele e um parado como os outros.
        visto = (t.get("labels") or {}).get("herdr.seen")
        if estado == "done" and visto == str(t.get("turn")):
            estado = "idle"
        # A pasta do programa que esta na frente, e nao a de quando o terminal
        # abriu: o Pi roda em D:\\workspace\\x dentro de um shell aberto em D:\\.
        cwd = (t.get("foreground") or {}).get("cwd") or t.get("cwd") or ""
        ms = t.get("status_ms")
        fora.append({"pane_id": pane, "state": estado, "agent": agente,
                     "cwd": cwd, "repo": repo_de(cwd),
                     "state_ts": ms / 1000 if isinstance(ms, int) else None})
    return fora


def _pedir(metodo):
    """Uma pergunta ao nucleo: uma linha de JSON para la, uma para ca."""
    pedido = json.dumps({"jsonrpc": "2.0", "id": 1, "method": metodo,
                         "params": {}}).encode() + b"\n"
    resposta = b""
    if os.name == "nt":
        # shortcut: o pipe nao tem prazo, e um nucleo travado prende esta thread;
        # o painel cai para `online: false` sozinho. Se acontecer, overlapped I/O.
        with open(SOQUETE, "r+b", buffering=0) as canal:
            canal.write(pedido)
            while not resposta.endswith(b"\n"):
                pedaco = canal.read(65536)
                if not pedaco:
                    break
                resposta += pedaco
        return resposta.decode("utf-8", "replace")
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as canal:
        canal.settimeout(TIMEOUT_S)
        canal.connect(SOQUETE)
        canal.sendall(pedido)
        while not resposta.endswith(b"\n"):
            pedaco = canal.recv(65536)
            if not pedaco:
                break
            resposta += pedaco
    return resposta.decode("utf-8", "replace")


def consultar():
    """Uma consulta. Devolve a lista, ou None quando nao deu para saber."""
    try:
        return parse_agentes(_pedir("terminal.list"))
    except OSError:
        return None


def _aplicar(agentes, ao_consultar=None):
    """Guarda o resultado de uma consulta. `None` marca offline mas PRESERVA a
    ultima lista conhecida: durante uma falha passageira, dado velho e melhor do
    que tela vazia, e `online` diz que ele e velho.

    `ao_consultar` recebe o `online` resultante desta consulta. Ele existe para
    que este modulo nao precise conhecer quem depende dele — a API liga os dois.
    """
    with _lock:
        if agentes is None:
            _retrato["online"] = False
        else:
            _retrato["online"] = True
            _retrato["agents"] = agentes
            _retrato["ts"] = time.time()

    # Avisa DEPOIS de gravar, e com o mesmo `online` que snapshot() devolveria:
    # quem escuta tem que ver a mesma verdade que quem le, guarda de frescor
    # inclusa — um calculo em paralelo nao teria essa guarda.
    if ao_consultar:
        try:
            ao_consultar(snapshot()["online"])
        except Exception:
            pass    # o sensor nunca morre por causa de quem ele avisa


def snapshot():
    """Retrato corrente. Copia rasa: quem le nao mexe no que a thread escreve.

    `online` some (vira False) quando o retrato esta mais velho que
    RETRATO_MAX_IDADE_S, mesmo que a ultima consulta guardada tenha tido
    sucesso — ver o comentario da constante. Sem esta guarda, uma thread
    `_laco` morta (ou so lenta) congelaria `online: True` com uma lista cada
    vez mais velha, e `fundir` sobreporia essa foto parada por cima da nossa
    propria maquina de estados.
    """
    with _lock:
        online = _retrato["online"]
        if online and (time.time() - _retrato["ts"]) > RETRATO_MAX_IDADE_S:
            online = False
        return {"online": online,
                "agents": list(_retrato["agents"]),
                "ts": _retrato["ts"]}


def _laco(ao_consultar=None):
    while True:
        try:
            _aplicar(consultar(), ao_consultar=ao_consultar)
        except Exception:
            # O sensor e um extra: um erro nao previsto aqui (e nao coberto
            # pelo try/except de `consultar`) nao pode matar a thread. Uma thread morta congelava
            # `_retrato` para sempre antes da guarda de frescor em snapshot();
            # com ela, o pior caso agora e `online` virar False depois de
            # RETRATO_MAX_IDADE_S — nunca um retrato imovel eternamente vivo.
            pass
        time.sleep(CONSULTA_S)


_binario_ativo = None   # caminho do binario em uso, para status()/health


def start(ao_consultar=None):
    """Liga o sensor. Sem herdr instalado, nao faz nada e nao reclama.

    `ao_consultar`, se dado, e chamado a cada ciclo com o `online` daquela
    consulta — repassado ate `_laco`/`_aplicar`, que e quem de fato o invoca.

    Devolve o caminho do binario (util para o log de boot) ou None.
    """
    global _binario_ativo
    binario = achar_binario()
    if not binario:
        return None
    _binario_ativo = binario
    t = threading.Thread(target=_laco, args=(ao_consultar,), daemon=True)
    t.start()
    return binario


def status():
    """Estado do sensor, para diagnostico via /health. Nunca levanta.

    Separado de `snapshot()` porque serve outra pergunta: nao "quais agentes",
    e sim "o sensor esta funcionando" — achou o binario? o retrato esta
    online? ha quanto tempo veio a ultima consulta boa?
    """
    r = snapshot()
    idade = (time.time() - r["ts"]) if r["ts"] else None
    return {
        "binario": _binario_ativo,
        "online": r["online"],
        "retrato_idade_s": round(idade, 1) if idade is not None else None,
    }


# ---- Escrever no terminal ----
# Ate aqui este modulo so LIA. Daqui para baixo ele age, e a diferenca de risco
# e categorica: o pior defeito de um leitor e mentir, o de um escritor e agir
# sem que voce queira. Por isso quem chama NAO passa texto livre — ver a lista
# branca em claude_metrics_api.py. Aqui embaixo o texto ja chegou aprovado.
def enviar(pane_id, texto):
    """Escreve `texto` no pane e manda Enter, de forma atomica.

    Devolve True quando o herdr aceitou. False em qualquer duvida — e falso NAO
    significa que nada foi escrito: se o comando estourou o timeout depois de
    ter escrito, o efeito aconteceu e nos nao soubemos. Quem chama tem que
    tratar isto como "nao sei", nunca como "nao fez".
    """
    binario = _binario_ativo or achar_binario()
    if not binario or not pane_id or not texto:
        return False
    try:
        r = subprocess.run([binario, "send", pane_id, texto],
                           capture_output=True, text=True,
                           encoding="utf-8", errors="replace",
                           timeout=TIMEOUT_S, creationflags=SEM_JANELA)
    except (OSError, ValueError, subprocess.SubprocessError):
        return False
    return r.returncode == 0


# Quantas linhas da tela devolver. O formulario de aprovacao cabe folgado em 50.
LER_LINHAS = 50

# As UNICAS teclas que este modulo manda. A lista branca mora aqui, no modulo
# que age, e nao em quem chama — e a mesma razao da lista branca de comandos em
# claude_metrics_api.py: a API escuta em 0.0.0.0 sem autenticacao, e tecla
# arbitraria vinda da rede seria um teclado apontado para os seus agentes.
#
# Tres bastam para responder um seletor: subir, descer, confirmar. `Escape` e
# `C-c` ficam de fora de proposito — cancelar o turno de um agente pela rede nao
# e uma acao que o painel precise oferecer, e o custo de um toque errado nela e
# alto demais.
TECLAS_OK = ("Up", "Down", "Enter")

# O unico nome que o herdr-core escreve diferente; o resto so muda de caixa.
TECLA_HC = {"Escape": "esc"}


def ler_pane(pane_id, linhas=LER_LINHAS):
    """As ultimas `linhas` da tela de um pane, em texto. Vazia se nao deu.

    Vazio significa "nao consegui", e quem chama trata como "sem formulario" —
    que e o comportamento seguro: o painel mostra o bloqueio sem botao, em vez
    de mostrar um botao que talvez nao corresponda ao que esta na tela.

    So a tela, sem o historico: pedir historico faria o herdr-core ROLAR o
    programa na sua frente para copia-lo.
    """
    binario = _binario_ativo or achar_binario()
    if not binario or not pane_id:
        return ""
    try:
        # encoding explicito: sem ele o subprocess decodifica pelo locale
        # (cp1252 no Windows), e a caixa e as setas da tela estouram dentro da
        # thread leitora, que devolve stdout None.
        r = subprocess.run([binario, "read", pane_id],
                           capture_output=True, text=True,
                           encoding="utf-8", errors="replace",
                           timeout=TIMEOUT_S, creationflags=SEM_JANELA)
    except (OSError, ValueError, subprocess.SubprocessError):
        return ""
    if r.returncode != 0:
        return ""
    return "\n".join((r.stdout or "").rstrip().splitlines()[-linhas:])


def enviar_teclas(pane_id, teclas, permitidas=TECLAS_OK):
    """Manda teclas da lista branca para o pane. False em qualquer duvida.

    `permitidas` troca a lista so para quem ja provou que o pedido veio desta
    maquina (o /enviar da API, com o Escape); a rede fica com TECLAS_OK.

    TODAS numa chamada so, e nao uma por tecla: entre duas chamadas o agente
    pode redesenhar a tela, e aí as setas seguintes passariam a contar a partir
    de outro estado — parando o cursor em outra opcao.

    Como em `enviar`, False NAO significa que nada foi enviado: um timeout
    depois de o herdr ter aceitado deixa o efeito feito e nos sem saber.
    """
    binario = _binario_ativo or achar_binario()
    if not binario or not pane_id or not teclas:
        return False
    if not all(t in permitidas for t in teclas):
        return False
    try:
        r = subprocess.run([binario, "keys", pane_id,
                            *(TECLA_HC.get(t, t.lower()) for t in teclas)],
                           capture_output=True, text=True,
                           encoding="utf-8", errors="replace",
                           timeout=TIMEOUT_S, creationflags=SEM_JANELA)
    except (OSError, ValueError, subprocess.SubprocessError):
        return False
    return r.returncode == 0
