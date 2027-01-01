#!/usr/bin/env python3
"""O que o hook manda para a API. Roda o arquivo de verdade no node, com o
`http.request` trocado por um que imprime o corpo: a porta 8787 é a da API viva.
"""

import json
import os
import shutil
import subprocess
import unittest
from unittest import mock

HOOK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "claude_hook.cjs")
SEM_REDE = ("require('http').request = () => ({ setTimeout() {}, on() {}, "
            "end(corpo) { process.stdout.write(corpo); } });"
            "require(process.argv[1]);")


@unittest.skipUnless(shutil.which("node"), "sem node nesta máquina")
class TesteHook(unittest.TestCase):

    def enviado(self, **evento):
        r = subprocess.run(["node", "-e", SEM_REDE, HOOK],
                           input=json.dumps({"session_id": "s1", **evento}),
                           capture_output=True, encoding="utf-8", timeout=20)
        self.assertEqual(r.returncode, 0, r.stderr)
        return json.loads(r.stdout) if r.stdout else None

    def test_manda_o_terminal_do_herdr_core(self):
        # E a chave que casa a sessao com o agente do herdr: sem ela o mesmo
        # Claude apareceria duas vezes no painel.
        with mock.patch.dict(os.environ, {"HC_TERMINAL_ID": "t7"}):
            self.assertEqual(self.enviado(hook_event_name="SessionStart",
                                          source="startup")["herdr_pane_id"], "t7")

    def test_sessao_nova_nasce_ociosa(self):
        for origem in ("startup", "resume", "clear"):
            corpo = self.enviado(hook_event_name="SessionStart", source=origem)
            self.assertEqual(corpo["state"], "idle", origem)

    def test_compactacao_no_meio_do_turno_nao_para_a_sessao(self):
        # 23/12/2026: a compactação automática dispara `SessionStart` com o turno
        # correndo, e a placa mostrou NADA RODANDO com a sessão trabalhando.
        self.assertIsNone(self.enviado(hook_event_name="SessionStart",
                                       source="compact"))

    def test_turno_encerrado_com_trabalho_em_segundo_plano_continua_rodando(self):
        # A sessão espera um comando ou subagente e volta sozinha quando ele acaba.
        tarefa = [{"id": "t1", "type": "subagent", "status": "running"}]
        corpo = self.enviado(hook_event_name="Stop", background_tasks=tarefa)
        self.assertEqual((corpo["event"], corpo["state"]), ("Stop", "working"))
        for sem in ({"background_tasks": []}, {}):       # {}: Claude Code antigo
            corpo = self.enviado(hook_event_name="Stop", **sem)
            self.assertEqual(corpo["state"], "idle")

    def test_vigia_de_artifact_nao_e_trabalho_em_andamento(self):
        # 28/12/2026: publicar um artifact deixa um `monitor` aberto por horas, à
        # espera de comentário, e a sessão parada ficava rodando no painel.
        vigia = {"id": "s1", "type": "monitor", "status": "running",
                 "description": "live updates for artifact "
                                "https://claude.ai/artifact/x (watch requested)"}
        comando = {"id": "b1", "type": "monitor", "status": "running",
                   "description": "espera o fim", "command": "sleep 20"}
        for tarefas, esperado in (([vigia], "idle"), ([comando], "working"),
                                  ([vigia, comando], "working")):
            corpo = self.enviado(hook_event_name="Stop", background_tasks=tarefas)
            self.assertEqual(corpo["state"], esperado, tarefas)


if __name__ == "__main__":
    unittest.main(verbosity=2)
