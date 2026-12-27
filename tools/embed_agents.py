#!/usr/bin/env python3
"""
Gera firmware_c6/include/embedded_agents.h e firmware_s3/include/embedded_agents.h
embutindo target_agent/agent_windows.ps1 e target_agent/agent_linux.py na flash.

Uso:
  py tools/embed_agents.py
"""

from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
WIN_SRC = ROOT / "target_agent" / "agent_windows.ps1"
LINUX_SRC = ROOT / "target_agent" / "agent_linux.py"

TARGETS = [
    ROOT / "firmware_c6" / "include" / "embedded_agents.h",
    ROOT / "firmware_s3" / "include" / "embedded_agents.h",
]


def make_raw_literal(name: str, text: str, delim: str) -> str:
    # Garante que o delimitador não apareça dentro do conteúdo
    while f"){delim}\"" in text:
        delim += "_"
    normalized = text.replace("\r\n", "\n").replace("\r", "\n").rstrip("\n") + "\n"
    return f'static const char {name}[] = R"{delim}({normalized}){delim}";\n'


def main() -> int:
    win_text = WIN_SRC.read_text(encoding="utf-8-sig")
    linux_text = LINUX_SRC.read_text(encoding="utf-8-sig")

    header = (
        "#pragma once\n"
        "// ARQUIVO GERADO AUTOMATICAMENTE por tools/embed_agents.py — NAO EDITE MANUALMENTE.\n"
        "// Para atualizar, edite target_agent/agent_windows.ps1 ou target_agent/agent_linux.py\n"
        "// e rode: py tools/embed_agents.py\n\n"
        + make_raw_literal("AGENT_WINDOWS_PS1", win_text, "AGENT_WIN")
        + "\n"
        + make_raw_literal("AGENT_LINUX_PY", linux_text, "AGENT_LINUX")
    )

    for dest in TARGETS:
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(header, encoding="utf-8")
        print(f"Gerado: {dest.relative_to(ROOT)} ({len(header)} bytes)")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
