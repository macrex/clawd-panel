#!/usr/bin/env python3
"""Converte uma foto para o QUADRO da placa (a tela de foto em tela cheia).

    python tools\\build_quadro.py minha_foto.jpg
    python tools\\atualizar_sprite.py sdcard\\clawd\\quadro.raw --sem-reiniciar
    python tools\\atualizar_sprite.py sdcard\\clawd\\quadro_deitado.raw

Gera duas fotos cruas, uma por orientacao: `quadro.raw` (320x480, em pe) e
`quadro_deitado.raw` (480x320). A foto inteira cabe na tela, com faixas pretas
onde a proporcao nao bate. Cada pixel e RGB565 little-endian, a ordem do
framebuffer, e a placa copia o arquivo direto para o canvas (ver abrirQuadro).

O RGB565 tem 32 niveis de vermelho e azul: um degrade suave (ceu, pele) vira
faixas. O pontilhado ordenado (Bayer 4x4) espalha o erro e as faixas somem.

A foto e de quem a escolhe e mora so no cartao: `sdcard/clawd/quadro*.raw`
esta no .gitignore.
"""

import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image

SAIDA = Path(__file__).resolve().parent.parent / "sdcard" / "clawd"
TAMANHOS = {"quadro.raw": (320, 480), "quadro_deitado.raw": (480, 320)}

BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6],
                  [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5


def encaixar(foto, w, h):
    """A foto inteira dentro de w x h, centrada sobre preto."""
    escala = min(w / foto.width, h / foto.height)
    nova = foto.resize((max(1, round(foto.width * escala)),
                        max(1, round(foto.height * escala))), Image.LANCZOS)
    tela = Image.new("RGB", (w, h))
    tela.paste(nova, ((w - nova.width) // 2, (h - nova.height) // 2))
    return tela


def rgb565(tela):
    """Bytes RGB565 little-endian, com pontilhado ordenado."""
    px = np.asarray(tela, dtype=np.float64)
    h, w, _ = px.shape
    ruido = np.tile(BAYER, (h // 4 + 1, w // 4 + 1))[:h, :w, None]
    passo = np.array([8.0, 4.0, 8.0])           # 5, 6 e 5 bits
    q = np.clip(np.floor(px / passo + ruido + 0.5), 0, [31, 63, 31])
    v = (q[..., 0].astype(np.uint16) << 11) | (q[..., 1].astype(np.uint16) << 5) \
        | q[..., 2].astype(np.uint16)
    return v.astype("<u2").tobytes()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("foto", type=Path)
    ap.add_argument("--saida", type=Path, default=SAIDA)
    args = ap.parse_args()

    foto = Image.open(args.foto).convert("RGB")
    args.saida.mkdir(parents=True, exist_ok=True)
    for nome, (w, h) in TAMANHOS.items():
        dados = rgb565(encaixar(foto, w, h))
        assert len(dados) == w * h * 2   # o tamanho que a placa confere
        (args.saida / nome).write_bytes(dados)
        print(f"{args.saida / nome}: {w}x{h}, {len(dados)} bytes", file=sys.stderr)


if __name__ == "__main__":
    main()
