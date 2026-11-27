"""Production QML source inventory, independent of in-tree build artifacts."""
from pathlib import Path


def production_qml_files(root: Path):
    # CMake registers Main.qml and production components under qml/.
    # Never traverse the project root (build, staging, tests, Qt imports).
    yield root / 'Main.qml'
    yield from sorted((root / 'qml').rglob('*.qml'))
