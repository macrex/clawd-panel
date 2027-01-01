# server/test_herdr.py
import json
import os
import subprocess
import threading
import time
import unittest
from unittest import mock

import herdr


def term(pane, estado, app="claude-code", cwd="D:\\", **k):
    """Um terminal como o `terminal.list` do herdr-core o devolve, reduzido."""
    return {"address": pane, "cwd": "D:\\", "state": "live", "turn": 3,
            "status": {"app": app, "state": estado}, "status_ms": 1798820835185,
            "foreground": {"cwd": cwd, "name": "node.exe", "pid": 1},
            "labels": {}, **k}


def lista(*terminais):
    return json.dumps({"jsonrpc": "2.0", "id": 1,
                       "result": {"hidden_finished": 5, "machines": [],
                                  "terminals": list(terminais)}})


SAIDA = lista(term("t7d", "idle", cwd="E:\\projetos\\pc"),
              term("t7f", "working", cwd="E:\\projetos\\esp32-s3"),
              term("t7c", "done", app="pi", cwd="D:\\workspace\\chamados"))


class TesteParse(unittest.TestCase):

    def test_le_a_saida_real(self):
        ags = herdr.parse_agentes(SAIDA)
        self.assertEqual([(a["pane_id"], a["agent"], a["state"], a["repo"])
                          for a in ags],
                         [("t7d", "claude", "idle", "pc"),
                          ("t7f", "claude", "working", "esp32-s3"),
                          ("t7c", "pi", "done", "chamados")])
        # O relogio e do herdr-core, em ms: nada a observar deste lado.
        self.assertAlmostEqual(ags[0]["state_ts"], 1798820835.185)

    def test_entrada_podre_e_nao_sei_e_nao_lista_vazia(self):
        # Nunca levanta, e nunca vira "nenhum agente": [] tiraria todos da tela.
        for ruim in ("", "nao e json", "[]", "{}", '{"result":{}}', None,
                     '{"result":{"terminals":"x"}}', '{"result":[1]}',
                     '{"error":{"message":"x"}}'):
            self.assertIsNone(herdr.parse_agentes(ruim), repr(ruim))
        self.assertEqual(herdr.parse_agentes(lista()), [])

    def test_terminal_sem_agente_fica_de_fora(self):
        # Um shell nao fala de estado: `status` vem null.
        ags = herdr.parse_agentes(lista(
            dict(term("t1", "idle"), status=None), {"status": {"state": "idle"}},
            "x", term("t2", "idle")))
        self.assertEqual([a["pane_id"] for a in ags], ["t2"])

    def test_turno_ja_visto_deixa_de_ser_done(self):
        # O herdr-core diz `done` ate o turno seguinte; quem sabe se voce viu e
        # o rotulo que o aplicativo grava com o numero do turno.
        ags = herdr.parse_agentes(lista(
            term("t1", "done", labels={"herdr.seen": "3"}),
            term("t2", "done", labels={"herdr.seen": "2"}),
            term("t3", "done")))
        self.assertEqual([a["state"] for a in ags], ["idle", "done", "done"])

    def test_claude_de_outra_maquina_fica_de_fora(self):
        # A API de la ja o publica; os outros agentes de la so chegam por aqui.
        ags = herdr.parse_agentes(lista(term("mac/t1", "working"),
                                        term("mac/t2", "working", app="pi")))
        self.assertEqual([a["pane_id"] for a in ags], ["mac/t2"])

    def test_sem_processo_na_frente_vale_a_pasta_de_abertura(self):
        a, = herdr.parse_agentes(lista(dict(term("t1", "idle"), foreground=None,
                                            status_ms=None, cwd="/home/x/proj")))
        self.assertEqual(a["repo"], "proj")
        self.assertIsNone(a["state_ts"])

    def test_repo_sai_do_cwd_nos_dois_separadores(self):
        self.assertEqual(herdr.repo_de(r"E:\OneDrive\projetos\esp32-s3"), "esp32-s3")
        self.assertEqual(herdr.repo_de("/home/x/proj/"), "proj")
        self.assertEqual(herdr.repo_de(""), "")
        self.assertEqual(herdr.repo_de(None), "")


class TesteConsulta(unittest.TestCase):

    def setUp(self):
        herdr._retrato = {"online": False, "agents": [], "ts": 0.0}

    def test_consulta_boa_devolve_agentes(self):
        with mock.patch.object(herdr, "_pedir", return_value=SAIDA) as pedir:
            self.assertEqual(len(herdr.consultar()), 3)
        pedir.assert_called_once_with("terminal.list")

    def test_nucleo_fora_do_ar_devolve_None(self):
        # None e "nao deu para saber"; [] e "nenhum agente". Confundir os dois
        # faria o painel esvaziar sozinho quando o herdr piscasse.
        with mock.patch.object(herdr, "_pedir", side_effect=FileNotFoundError()):
            self.assertIsNone(herdr.consultar())

    def test_uma_falha_preserva_o_retrato_anterior(self):
        # Uma consulta ruim isolada nao pode piscar o painel.
        herdr._aplicar(herdr.parse_agentes(SAIDA))
        self.assertTrue(herdr.snapshot()["online"])
        herdr._aplicar(None)
        r = herdr.snapshot()
        self.assertFalse(r["online"])
        self.assertEqual(len(r["agents"]), 3)   # o que sabiamos continua la

    def test_snapshot_e_copia(self):
        # Quem le nao pode mexer no que a thread escreve.
        herdr._aplicar(herdr.parse_agentes(SAIDA))
        r = herdr.snapshot()
        r["agents"].append({"pane_id": "invadido"})
        self.assertEqual(len(herdr.snapshot()["agents"]), 3)

    def test_callback_recebe_o_online_de_cada_ciclo(self):
        vistos = []
        herdr._aplicar(herdr.parse_agentes(SAIDA), ao_consultar=vistos.append)
        herdr._aplicar(None, ao_consultar=vistos.append)
        self.assertEqual(vistos, [True, False])

    def test_callback_que_explode_nao_derruba_o_sensor(self):
        # O sensor nunca pode morrer por causa de quem ele avisa.
        def ruim(_):
            raise RuntimeError("boom")
        herdr._aplicar(herdr.parse_agentes(SAIDA), ao_consultar=ruim)
        self.assertTrue(herdr.snapshot()["online"])

    def test_sem_callback_continua_funcionando(self):
        herdr._aplicar(herdr.parse_agentes(SAIDA))
        self.assertTrue(herdr.snapshot()["online"])


class TesteBinario(unittest.TestCase):

    def test_o_herdr_antigo_nao_serve(self):
        # HERDR_BIN_PATH ainda aponta para o multiplexador antigo nesta maquina:
        # foi ele, instalado e sem servidor, que deixou o painel sem os Pi.
        with mock.patch.dict(os.environ, {"HERDR_BIN_PATH": __file__}), \
             mock.patch.object(herdr.shutil, "which", return_value=None) as which, \
             mock.patch.object(herdr, "CAMINHOS_PADRAO", ()):
            self.assertIsNone(herdr.achar_binario())
        which.assert_called_once_with("herdr-core")


class TesteFrescor(unittest.TestCase):
    """`snapshot()` nao pode devolver online:True para um retrato congelado —
    ver o comentario de RETRATO_MAX_IDADE_S. `_laco` tambem nao pode morrer
    numa excecao nao prevista, porque e essa morte que congela o retrato."""

    def setUp(self):
        self.retrato_original = herdr._retrato
        herdr._retrato = {"online": False, "agents": [], "ts": 0.0}

    def tearDown(self):
        herdr._retrato = self.retrato_original

    def test_retrato_recente_continua_online(self):
        herdr._retrato = {"online": True, "agents": herdr.parse_agentes(SAIDA),
                           "ts": time.time()}
        self.assertTrue(herdr.snapshot()["online"])

    def test_retrato_velho_vira_online_false(self):
        # A ultima consulta boa foi ha mais tempo do que RETRATO_MAX_IDADE_S
        # permite: dado morto nao pode passar por vivo.
        velho = time.time() - herdr.RETRATO_MAX_IDADE_S - 1
        herdr._retrato = {"online": True, "agents": herdr.parse_agentes(SAIDA),
                           "ts": velho}
        r = herdr.snapshot()
        self.assertFalse(r["online"])
        # A lista velha continua visivel: online e que muda, nao os dados.
        self.assertEqual(len(r["agents"]), 3)

    def test_laco_sobrevive_a_excecao_e_continua_consultando(self):
        # Se `_laco` morresse na primeira excecao, a segunda chamada a
        # `consultar` nunca aconteceria e `online` ficaria False para sempre —
        # exatamente o bug oposto ao que este branch foi escrito para
        # corrigir (um retrato congelado em True).
        chamadas = {"n": 0}

        def consultar_falho():
            chamadas["n"] += 1
            if chamadas["n"] == 1:
                raise RuntimeError("falha simulada, nao prevista")
            return herdr.parse_agentes(SAIDA)

        with mock.patch.object(herdr, "consultar", side_effect=consultar_falho), \
             mock.patch.object(herdr, "CONSULTA_S", 0.01):
            t = threading.Thread(target=herdr._laco, daemon=True)
            t.start()
            deadline = time.time() + 2.0
            while chamadas["n"] < 2 and time.time() < deadline:
                time.sleep(0.01)

        self.assertGreaterEqual(chamadas["n"], 2, "a thread morreu na 1a excecao")
        self.assertTrue(herdr.snapshot()["online"])


class TesteLerPane(unittest.TestCase):

    def setUp(self):
        self.real = subprocess.run
        herdr._binario_ativo = "herdr-fake"

    def tearDown(self):
        subprocess.run = self.real
        herdr._binario_ativo = None

    def falso_run(self, saida="", codigo=0, excecao=None):
        def run(*a, **k):
            self.chamada = (a, k)
            if excecao:
                raise excecao
            return subprocess.CompletedProcess(a[0], codigo, saida, "")
        return run

    def test_devolve_as_ultimas_linhas_da_tela(self):
        # Sem o vazio do pe: o rodape da CLI e o que interessa em 3 linhas.
        subprocess.run = self.falso_run("1\n2\n3\n4\n\n  \n")
        self.assertEqual(herdr.ler_pane("t7", linhas=3), "2\n3\n4")
        args, kwargs = self.chamada
        self.assertEqual(args[0], ["herdr-fake", "read", "t7"])
        self.assertEqual(kwargs["creationflags"], herdr.SEM_JANELA)

    def test_falha_devolve_string_vazia(self):
        # "" e "nao consegui ler". Quem chama trata como "sem formulario", que
        # e o comportamento seguro: mostra sem botao em vez de botao errado.
        for run in (self.falso_run("", codigo=1),
                    self.falso_run(excecao=subprocess.TimeoutExpired("herdr", 2)),
                    self.falso_run(excecao=FileNotFoundError())):
            subprocess.run = run
            self.assertEqual(herdr.ler_pane("w0:p1"), "")

    def test_sem_pane_nao_chama_nada(self):
        subprocess.run = self.falso_run("x")
        self.chamada = None
        self.assertEqual(herdr.ler_pane(""), "")
        self.assertIsNone(self.chamada)

    def test_decodifica_como_utf8_e_nao_como_o_locale(self):
        # A tela vem cheia de caixa (│ ╭ ╰ ❯) e acento. Sem `encoding="utf-8"` o
        # subprocess decodifica pelo locale — cp1252 nesta maquina — e estoura
        # UnicodeDecodeError DENTRO da thread leitora, que engole a excecao e
        # devolve stdout=None. Aconteceu na primeira leitura real.
        subprocess.run = self.falso_run("x")
        herdr.ler_pane("w0:p1")
        self.assertEqual(self.chamada[1]["encoding"], "utf-8")
        self.assertEqual(self.chamada[1]["errors"], "replace")

    def test_stdout_nulo_vira_string_vazia(self):
        # O caso acima: returncode 0 e stdout None. Devolver None faria quem
        # chama estourar em `len()`, longe daqui.
        def run(*a, **k):
            return subprocess.CompletedProcess(a[0], 0, None, "")
        subprocess.run = run
        self.assertEqual(herdr.ler_pane("w0:p1"), "")


class TesteEnviarTeclas(unittest.TestCase):

    def setUp(self):
        self.real = subprocess.run
        herdr._binario_ativo = "herdr-fake"
        self.chamada = None

    def tearDown(self):
        subprocess.run = self.real
        herdr._binario_ativo = None

    def falso_run(self, codigo=0, excecao=None):
        def run(*a, **k):
            self.chamada = (a, k)
            if excecao:
                raise excecao
            return subprocess.CompletedProcess(a[0], codigo, "", "")
        return run

    def test_manda_as_teclas_numa_chamada_so(self):
        # Uma chamada e nao uma por tecla: entre duas chamadas o agente pode
        # redesenhar, e as setas passariam a contar a partir de outra tela.
        subprocess.run = self.falso_run()
        self.assertTrue(herdr.enviar_teclas("w0:p1", ["Down", "Down"]))
        self.assertEqual(self.chamada[0][0],
                         ["herdr-fake", "keys", "w0:p1", "down", "down"])

    def test_o_escape_tem_outro_nome_no_herdr_core(self):
        subprocess.run = self.falso_run()
        herdr.enviar_teclas("t7", ["Escape"], permitidas=("Escape",))
        self.assertEqual(self.chamada[0][0], ["herdr-fake", "keys", "t7", "esc"])

    def test_tecla_fora_da_lista_branca_e_recusada_sem_chamar(self):
        # A recusa mora AQUI, no modulo que age, e nao em quem chama. Uma tecla
        # arbitraria vinda da rede seria um teclado apontado para os seus
        # agentes — e este e o unico ponto por onde ela passaria.
        subprocess.run = self.falso_run()
        for ruim in (["rm -rf /"], ["Enter", "y"], ["C-c"], ["Left"], []):
            self.assertFalse(herdr.enviar_teclas("w0:p1", ruim), repr(ruim))
        self.assertIsNone(self.chamada)

    def test_falha_devolve_False(self):
        for run in (self.falso_run(codigo=1),
                    self.falso_run(excecao=subprocess.TimeoutExpired("herdr", 2))):
            subprocess.run = run
            self.assertFalse(herdr.enviar_teclas("w0:p1", ["Enter"]))


if __name__ == "__main__":
    unittest.main(verbosity=2)
