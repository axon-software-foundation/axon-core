"""Regress the real pinned-source patch, including editor formatting and safe recovery."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tarfile
import tempfile

ARCHIVE_SHA256 = "1deae9d4917bd069c46c25c6ddbe51a2ef06cc7c12e6a10132af4fa0fb834a14"
HEADERS = {
    "common/types/validity_mask.hpp": (
        "1bc2cdb1fca6264a931dc33ea9739bad3843bd8c05bac1d4f8b964ce40659d87",
        "32c45ca027babe7bfdcd4188bce5509654d294fb3b7565dfcfdbe9b0cde67f12",
    ),
    "common/helper.hpp": (
        "fcbaf8e10f0f4b091b33ef03e01859d0c6a7c42ea524fdc3ab4057e19deae000",
        "6c3eb7da3d351319a6b92cf386bf3d4f730345852dc54837b54f1bff1e6d3c90",
    ),
}
VALIDITY, HELPER = HEADERS
OLD_ENTRY = b"return (count + (BITS_PER_VALUE - 1)) / BITS_PER_VALUE;"
NEW_ENTRY = b"return count / BITS_PER_VALUE + (count % BITS_PER_VALUE != 0);"


# Emulate the relevant Windows CRT text-write behavior on non-Windows CI too.
# Use a function: unlike macro arguments, function variables preserve literal
# backslashes on every supported CMake version, independently of CMP0219.
WINDOWS_TEXT_WRITE_PRELUDE = r'''
cmake_minimum_required(VERSION 3.20)
function(file)
    if("${ARGV0}" STREQUAL "WRITE")
        if(WIN32)
            _file(WRITE "${ARGV1}" "${ARGV2}")
        else()
            string(REPLACE "\n" "\r\n" AXON_TEST_TEXT_WRITE_CONTENT "${ARGV2}")
            _file(WRITE "${ARGV1}" "${AXON_TEST_TEXT_WRITE_CONTENT}")
        endif()
    else()
        _file(${ARGV})
        # READ and SHA256 are the result-producing commands used by this patch.
        if("${ARGV0}" STREQUAL "READ" OR "${ARGV0}" STREQUAL "SHA256")
            set("${ARGV2}" "${${ARGV2}}" PARENT_SCOPE)
        endif()
    endif()
endfunction()
'''

def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake", required=True)
    parser.add_argument("--script", required=True, type=Path)
    parser.add_argument("--archive", required=True, type=Path)
    args = parser.parse_args()
    # Pin both the archive and the extracted members. Never extract arbitrary paths.
    hasher = hashlib.sha256()
    with args.archive.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            hasher.update(block)
    if hasher.hexdigest() != ARCHIVE_SHA256:
        raise RuntimeError("Unexpected DuckDB source archive SHA256")
    original = {}
    with tarfile.open(args.archive, "r:gz") as archive:
        for relative, (expected, _) in HEADERS.items():
            member = archive.getmember("duckdb-2.0.1/src/include/duckdb/" + relative)
            if not member.isfile():
                raise RuntimeError("Expected a regular pinned source header")
            stream = archive.extractfile(member)
            if stream is None:
                raise RuntimeError("Missing pinned source header")
            with stream:
                original[relative] = stream.read()
            if digest(original[relative]) != expected:
                raise RuntimeError("Unexpected pristine header: " + relative)
    script = args.script.read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="axon duckdb source patch ") as temporary:
        root = Path(temporary)

        def run_case(name, contents, code=script, success=True):
            case = root / name
            paths = {}
            for relative, data in contents.items():
                path = case / "src/include/duckdb" / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
                paths[relative] = path
            patch = case / "PatchDuckdbSource.cmake"
            patch.write_bytes(code.encode("utf-8"))
            process = subprocess.run(
                [args.cmake, "-DSOURCE_DIR=" + case.as_posix(), "-P", patch.as_posix()],
                capture_output=True, text=True, encoding="utf-8", errors="replace",
                timeout=15, check=False,
            )
            if (process.returncode == 0) != success:
                raise RuntimeError(name + "\n" + process.stdout + process.stderr)
            if success and "CMake Warning" in process.stdout + process.stderr:
                raise RuntimeError(name + ": unexpected CMake warning\n" + process.stdout + process.stderr)
            output = {relative: path.read_bytes() for relative, path in paths.items()}
            if success:
                for relative, data in output.items():
                    if digest(data) != HEADERS[relative][1]:
                        raise RuntimeError(name + ": final header digest mismatch")
            elif output != contents:
                raise RuntimeError(name + ": failed patch modified source headers")
            if list(case.rglob("*.axon-patch.tmp")):
                raise RuntimeError(name + ": temporary candidate was left behind")
            print("PASS " + name)
            return output, paths, patch, case

        # Exercise literal Windows backslashes even on Unix, where the previous
        # macro incorrectly re-evaluates \U, \n and \t as CMake escape prefixes.
        probe_output = root / "writer-probe.txt"
        probe_script = root / "writer-probe.cmake"
        literal = r"C:\Users\developer\models\new\task\data"
        probe_script.write_text(WINDOWS_TEXT_WRITE_PRELUDE +
                                '\nset(AXON_TEST_LITERAL [==[' + literal + ']==])\n' +
                                'file(WRITE "' + probe_output.as_posix() +
                                '" "${AXON_TEST_LITERAL}\\nfirst\\nsecond\\n")\n', encoding="utf-8")
        probe_result = subprocess.run([args.cmake, "-P", probe_script.as_posix()], check=True,
                                      capture_output=True, timeout=15)
        if b"CMake Warning" in probe_result.stdout + probe_result.stderr:
            raise RuntimeError("Unexpected CMake warning in the Windows writer/backslash probe")
        expected = literal.encode("ascii") + b"\r\nfirst\r\nsecond\r\n"
        if probe_output.read_bytes() != expected:
            raise RuntimeError("Windows writer/backslash probe did not preserve the expected bytes")

        patched, paths, patch, case = run_case("pristine LF", original)
        times = {key: path.stat().st_mtime_ns for key, path in paths.items()}
        repeat_result = subprocess.run(
            [args.cmake, "-DSOURCE_DIR=" + case.as_posix(), "-P", patch.as_posix()],
            check=True, capture_output=True, timeout=15,
        )
        if b"CMake Warning" in repeat_result.stdout + repeat_result.stderr:
            raise RuntimeError("Unexpected CMake warning during idempotent patch application")
        if times != {key: path.stat().st_mtime_ns for key, path in paths.items()}:
            raise RuntimeError("Idempotent patch rewrote a header")
        print("PASS repeat preserves timestamps")
        run_case("Windows text writer", original, WINDOWS_TEXT_WRITE_PRELUDE + script)
        run_case("CRLF script", original, script.replace("\n", "\r\n"))
        run_case("editor expands tabs", original, script.expandtabs(4))
        run_case("editor reindents CRLF", original,
                 "\r\n".join(line.lstrip() for line in script.expandtabs(4).splitlines()) + "\r\n")
        partial = dict(original)
        partial[VALIDITY] = partial[VALIDITY].replace(OLD_ENTRY, NEW_ENTRY)
        if digest(partial[VALIDITY]) != "924f043614e64cf54d218fef36d1d6d7fc1bcc04264059195d8e64399ee9c8a6":
            raise RuntimeError("Invalid interrupted-patch fixture")
        run_case("recover recognized partial patch", partial)
        run_case("resume patched validity", {VALIDITY: patched[VALIDITY], HELPER: original[HELPER]})
        run_case("resume patched helper", {VALIDITY: original[VALIDITY], HELPER: patched[HELPER]})
        unknown = dict(original)
        unknown[HELPER] += b"// unreviewed edit\n"
        run_case("unknown helper leaves both headers intact", unknown, success=False)
        unknown = dict(original)
        unknown[VALIDITY] += b"// unreviewed edit\n"
        run_case("unknown validity leaves both headers intact", unknown, success=False)
        broken = script.replace("return count / BITS_PER_VALUE", "return 1 + count / BITS_PER_VALUE")
        if broken == script:
            raise RuntimeError("Candidate-failure fixture did not change the patch")
        run_case("bad candidate leaves both headers intact", original, broken, success=False)
    print("PASS source patch regression: 12 cases")


if __name__ == "__main__":
    main()
