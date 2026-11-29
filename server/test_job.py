#!/usr/bin/env python3
"""A API sobrevive ao fim de quem a subiu. Só stdlib — `python test_job.py`.

Existe por um bug real: em 29/11/2026 a API sumiu sem traceback. Um agente do
Claude Code a subira com `Start-Process`, e o shell dele roda num job do
Windows com KILL_ON_JOB_CLOSE — fechar a sessão matou a API junto, e a placa
passou a mostrar "Claude offline". O teste monta um job igual, sobe a API
dentro dele, fecha o job e confere que o processo novo continua vivo.
"""

import ctypes
import os
import subprocess
import sys
import time
import unittest

import claude_metrics_api as api

AQUI = os.path.dirname(os.path.abspath(__file__))

# O filho espera a linha do stdin para só agir depois de estar dentro do job.
FILHO = (
    "import sys, claude_metrics_api as api\n"
    "sys.stdin.readline()\n"
    "print(api.sair_do_job([sys.executable, '-c', 'import time; time.sleep(60)']))\n"
)


@unittest.skipUnless(sys.platform == "win32", "job object é do Windows")
class SaiDoJob(unittest.TestCase):
    def test_o_processo_novo_sobrevive_ao_job_fechar(self):
        k = ctypes.windll.kernel32
        k.CreateJobObjectW.restype = ctypes.c_void_p
        k.OpenProcess.restype = ctypes.c_void_p
        job = k.CreateJobObjectW(None, None)
        # JOBOBJECT_EXTENDED_LIMIT_INFORMATION; LimitFlags no deslocamento 16.
        info = (ctypes.c_ubyte * 144)()
        KILL_ON_JOB_CLOSE, BREAKAWAY_OK = 0x2000, 0x800
        ctypes.c_uint32.from_buffer(info, 16).value = KILL_ON_JOB_CLOSE | BREAKAWAY_OK
        self.assertTrue(k.SetInformationJobObject(ctypes.c_void_p(job), 9, info, 144))

        filho = subprocess.Popen([sys.executable, "-c", FILHO], cwd=AQUI, text=True,
                                 stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        h = k.OpenProcess(0x0100 | 0x0001, False, filho.pid)  # SET_QUOTA | TERMINATE
        self.assertTrue(k.AssignProcessToJobObject(ctypes.c_void_p(job), ctypes.c_void_p(h)))
        k.CloseHandle(ctypes.c_void_p(h))
        saida, _ = filho.communicate("\n", timeout=30)
        novo = saida.strip().splitlines()[-1]
        self.assertTrue(novo.isdigit(), f"a API ficou dentro do job: {saida!r}")
        neto = int(novo)

        k.CloseHandle(ctypes.c_void_p(job))  # a sessão do Claude Code fechando
        time.sleep(0.5)
        try:
            self.assertTrue(api.pid_alive(neto), "o job fechado levou a API junto")
        finally:
            subprocess.run(["taskkill", "/PID", str(neto), "/F"], capture_output=True)


if __name__ == "__main__":
    unittest.main()
