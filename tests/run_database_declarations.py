#!/usr/bin/env python3
"""Exercise native database declarations through the real CLI, without external services."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", type=Path, required=True)
    args = parser.parse_args()
    axon = args.axon.resolve()
    source = Path(__file__).resolve().parents[1]
    if not axon.is_file():
        parser.error("Axon executable does not exist")
    valid = 'database Catalog {driver sqlite database=":memory:"}\n'
    cases = [
        ("missing driver", 'database Bad {database=":memory:"}', "DatabaseDeclarationError:"),
        ("missing database", 'database Bad {driver sqlite}', "DatabaseDeclarationError:"),
        ("unknown driver", 'database Bad {driver unsupported database=":memory:"}', "DatabaseDeclarationError:"),
        ("unknown option", 'database Bad {driver sqlite database=":memory:" typo=true}', "DatabaseDeclarationError:"),
        ("invalid port", 'database Bad {driver postgresql database="postgres" port="5432"}', "DatabaseDeclarationError:"),
        ("invalid scalar type", 'database Bad {driver sqlite database=42}', "DatabaseDeclarationError:"),
        ("duplicate option", 'database Bad {driver sqlite driver sqlite database=":memory:"}', "DatabaseDeclarationError:"),
        ("duplicate name", valid + valid, "DatabaseDeclarationError:"),
        ("inline password", 'database Bad {driver postgresql database="postgres" password="DO_NOT_PRINT_SECRET"}', "DatabaseDeclarationError:"),
        ("inline connection string", 'database Bad {driver mongodb database="app" connection_string="DO_NOT_PRINT_SECRET"}', "DatabaseDeclarationError:"),
        ("dynamic variable", 'database Bad {driver sqlite database=missing}', "DatabaseDeclarationError:"),
        ("dynamic call", 'database Bad {driver sqlite database=file->read("missing")}', "DatabaseDeclarationError:"),
        ("compound expression", 'database Bad {driver sqlite database=":memory:"+"x"}', "DatabaseDeclarationError:"),
        ("interpolation", 'database Bad {driver sqlite database=f"{missing}"}', "DatabaseDeclarationError:"),
        ("container", 'database Bad {driver sqlite database=[]}', "DatabaseDeclarationError:"),
        ("reserved name", 'database __result__ {driver sqlite database=":memory:"}', "DatabaseDeclarationError:"),
        ("unknown reference", 'flow F {database Missing}', "FlowDatabaseError:"),
        ("non-database reference", 'func Other() {return 1} flow F {database Other}', "FlowDatabaseError:"),
        ("duplicate reference", valid+'flow F {database Catalog database Catalog}', "FlowDatabaseError:"),
        ("registry then reference", valid+'flow F {database={} database Catalog}', "FlowDatabaseError:"),
        ("reference then registry", valid+'flow F {database Catalog database={}}', "FlowDatabaseError:"),
        ("called reference", valid+'flow F {database Catalog()}', "FlowDatabaseError:"),
        ("indexed reference", valid+'flow F {database Catalog[0]}', "FlowDatabaseError:"),
        ("nested flow", 'flow F {database Inner {driver sqlite database=":memory:"}}', "FlowDatabaseError:"),
        ("nested main", 'main {database Inner {driver sqlite database=":memory:"}}', "DatabaseDeclarationError:"),
        ("nested function", 'func f() {database Inner {driver sqlite database=":memory:"}}', "DatabaseDeclarationError:"),
        ("nested agent", 'agent A {database Inner {driver sqlite database=":memory:"}}', "DatabaseDeclarationError:"),
        ("nested task", 'agent A {task T {database Inner {driver sqlite database=":memory:"}}}', "DatabaseDeclarationError:"),
        ("function collision", valid+'func Catalog() {return 1}', "DatabaseDeclarationError:"),
        ("agent collision", valid+'agent Catalog {}', "DatabaseDeclarationError:"),
        ("flow collision", valid+'flow Catalog {}', "DatabaseDeclarationError:"),
    ]
    with tempfile.TemporaryDirectory(prefix="axon database declaration acceptance ") as folder:
        root = Path(folder)
        cwd = root / "unrelated working directory"
        cwd.mkdir()
        env = dict(os.environ, AXON_PYTHON=sys.executable)

        def run(path, marker, expected=0):
            completed = subprocess.run([str(axon), "run", str(path)], cwd=cwd, env=env,
                                       stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                       encoding="utf-8", errors="replace", timeout=20)
            output = completed.stdout + completed.stderr
            if completed.returncode != expected or marker not in output:
                print(output, flush=True)
                raise RuntimeError(f"Unexpected result for {path.name}: expected exit {expected} and {marker}")
            if "SHOULD_NOT_RUN" in output or "DO_NOT_PRINT_SECRET" in output:
                raise RuntimeError("Rejected declaration ran main or leaked credentials")
            return output

        for label, newline in [("LF", b"\n"), ("CRLF", b"\r\n")]:
            target = root / label
            helper = target / "database_helpers"
            helper.mkdir(parents=True)
            for relative in ["database_declarations.axon", "database_helpers/connections.axon"]:
                data = (source / "examples/validation" / relative).read_bytes().replace(b"\r\n", b"\n")
                (target / relative).write_bytes(data.replace(b"\n", newline))
            run(target / "database_declarations.axon", "PASS database declaration acceptance")
            private = target / "private.axon"
            private.write_text('import "./database_helpers/connections.axon"\nmain {print(_PrivateCatalog)}\n', encoding="utf-8")
            run(private, "_PrivateCatalog", expected=1)
            for index, (name, text, marker) in enumerate(cases):
                path = target / f"negative-{index}.axon"
                program = text + '\nmain {print("SHOULD_NOT_RUN")}\n'
                path.write_bytes(program.encode().replace(b"\n", newline))
                run(path, marker, expected=1)
            print(f"PASS {label}: complete declaration example, private imports and {len(cases)} rejected contracts", flush=True)
    print("PASS native database declarations: real SQLite, compatibility, isolation and negative contracts")


if __name__ == "__main__":
    main()
