#!/usr/bin/env python3
#
# Copyright 2021 Google Inc. All rights reserved.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import filecmp
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import generate_grpc_examples
from util import args, flatc, flatc_path, root_path, rust_output_dirs, tests_path

# Specify the other paths that will be referenced
swift_code_gen = Path(root_path, "tests/swift/fuzzer/CodeGenerationTests")
ts_code_gen = Path(root_path, "tests/ts")
samples_path = Path(root_path, "samples")
examples_path = Path(root_path, "examples")
reflection_path = Path(root_path, "reflection")


# scripts/check_generate_code.py reports a tracked generated file that this
# script leaves untouched as an orphan. Record each output this script stands
# behind without writing it this run, under the path the gate passes in.
def note_unwritten(path):
  log = os.environ.get("FLATBUFFERS_REGEN_UNWRITTEN")
  if log:
    with open(log, "a", encoding="utf-8") as f:
      f.write(path + "\n")


# Generate the code for flatbuffers reflection schema
def flatc_reflection(options, location, target):
  full_options = ["--no-prefix"] + options
  temp_dir = ".tmp"
  flatc(
      full_options,
      prefix=temp_dir,
      schema="reflection.fbs",
      cwd=reflection_path,
  )
  new_reflection_path = Path(reflection_path, temp_dir, target)
  original_reflection_path = Path(root_path, location, target)
  if not filecmp.cmp(str(new_reflection_path), str(original_reflection_path)):
    shutil.rmtree(str(original_reflection_path), ignore_errors=True)
    shutil.move(str(new_reflection_path), str(original_reflection_path))
  else:
    # Left as is, so its mtime does not rebuild everything that includes it.
    note_unwritten(f"{location}/{target}")
  shutil.rmtree(str(Path(reflection_path, temp_dir)))


def flatc_annotate(schema, file, include=None, cwd=tests_path):
  cmd = [str(flatc_path)]
  if include:
    cmd += ["-I"] + [include]
  cmd += ["--annotate", schema, file]
  subprocess.run(cmd, cwd=str(cwd), check=True)


# Glob a pattern relative to file path
def glob(path, pattern):
  return [str(p) for p in path.glob(pattern)]


# flatc options that are shared
BASE_OPTS = ["--reflect-names", "--gen-mutable", "--gen-object-api"]
NO_INCL_OPTS = BASE_OPTS + ["--no-includes"]

# Language specific options
CS_OPTS = ["--csharp", "--cs-gen-json-serializer"]
CPP_OPTS = [
    "--cpp",
    "--gen-compare",
    "--gen-absl-hash",
] + (["--cpp-std", "c++0x"] if args.cpp_0x else [])

# What CMakeLists.txt's compile_schema_for_test passes (FLATC_OPT_COMP).
CPP_TEST_OPTS = BASE_OPTS + ["--cpp", "--gen-compare"]

CPP_17_OPTS = NO_INCL_OPTS + [
    "--cpp",
    "--cpp-std",
    "c++17",
    "--cpp-static-reflection",
    "--gen-object-api",
]
RUST_OPTS = BASE_OPTS + [
    "--rust",
    "--gen-all",
    "--gen-name-strings",
    "--rust-module-root-file",
    "--rust-object-api-raw-floats",
]
RUST_STANDALONE_OPTS = BASE_OPTS + [
    "--rust",
    "--gen-all",
    "--gen-name-strings",
    "--rust-object-api-raw-floats",
]
RUST_SERIALIZE_OPTS = BASE_OPTS + [
    "--rust",
    "--gen-all",
    "--gen-name-strings",
    "--rust-serialize",
    "--rust-module-root-file",
    "--rust-object-api-raw-floats",
]
TS_OPTS = ["--ts", "--gen-name-strings"]
LOBSTER_OPTS = ["--lobster"]
SWIFT_OPTS = ["--swift", "--gen-json-emit", "--bfbs-filenames", str(tests_path)]
SWIFT_OPTS_CODE_GEN = [
    "--swift",
    "--gen-json-emit",
    "--bfbs-filenames",
    str(swift_code_gen),
]
JAVA_OPTS = ["--java"]
KOTLIN_OPTS = ["--kotlin"]
PHP_OPTS = ["--php"]
DART_OPTS = ["--dart"]
DART_OBJECT_API_OPTS = DART_OPTS + ["--gen-object-api"]
GO_OPTS = ["--go", "--gen-object-api"]
PYTHON_OPTS = ["--python", "--python-typing", "--python-decode-obj-api-strings"]
BINARY_OPTS = ["-b", "--schema", "--bfbs-comments", "--bfbs-builtins"]
PROTO_OPTS = ["--proto"]

namespace_test_schemas = [
    "namespace_test/namespace_test1.fbs",
    "namespace_test/namespace_test2.fbs",
]

# Basic Usage

flatc(
    NO_INCL_OPTS
    + CPP_OPTS
    + CS_OPTS
    + [
        "--binary",
        "--java",
        "--kotlin",
        "--dart",
        "--go",
        "--lobster",
        "--php",
    ],
    schema="monster_test.fbs",
    include="include_test",
    data="monsterdata_test.json",
)

# Go outside tests/MyGame, each with the command that first produced it.
# Reference output for schemas tests/GoTest.sh compiles from its own copies.
flatc(GO_OPTS, schema="optional_scalars.fbs")
flatc(GO_OPTS, schema="include_test/sub/no_namespace.fbs")
flatc(GO_OPTS, schema="include_test/order.fbs", include="include_test/sub")

# Golden only: NamespaceA and NamespaceC import each other, a cycle Go rejects.
flatc(
    NO_INCL_OPTS + ["--go"],
    prefix="namespace_test",
    schema=namespace_test_schemas,
)

# Union-of-unions: Outer names the union Inner as a member, and flatc flattens
# Inner's members into it.
flatc(
    GO_OPTS,
    prefix="union_of_union_test",
    schema="union_of_union_test/union_of_union.fbs",
)

# The command examples/go-echo/README.md documents.
flatc(
    GO_OPTS + ["--go-module-name", "echo"],
    schema=["hero.fbs", "net.fbs"],
    cwd=Path(examples_path, "go-echo"),
)

flatc(
    NO_INCL_OPTS + DART_OPTS,
    schema="include_test/include_test1.fbs",
    include="include_test/sub",
)

flatc(
    NO_INCL_OPTS + DART_OPTS,
    schema="include_test/sub/include_test2.fbs",
    include="include_test",
)

flatc(
    NO_INCL_OPTS + TS_OPTS,
    cwd=ts_code_gen,
    schema="../monster_test.fbs",
    include="../include_test",
    data="../monsterdata_test.json",
)

flatc(
    ["--lua", "--bfbs-filenames", str(tests_path)],
    schema="monster_test.fbs",
    include="include_test",
)

"""NOTE: The C++ gRPC golden is generated with the callback API enabled so that
the repository goldens exercise the callback client & server code paths.
If you need the legacy (non-callback) variant for comparison, invoke flatc
manually without --grpc-callback-api; we intentionally do not keep both to
minimize golden churn."""
flatc(
    NO_INCL_OPTS + CPP_OPTS + ["--grpc", "--grpc-callback-api"],
    schema="monster_test.fbs",
    include="include_test",
    data="monsterdata_test.json",
)

# Also generate a suffix variant exercising the callback API to keep prior
# *_generated naming convention in sync with new callback additions.
flatc(
    NO_INCL_OPTS
    + CPP_OPTS
    + ["--grpc", "--grpc-callback-api", "--filename-suffix", "_generated"],
    schema="monster_test.fbs",
    include="include_test",
)

# The MonsterStorage service stubs grpc/tests builds against. The Python one
# comes from the --python call below.
flatc(
    NO_INCL_OPTS + ["--go"] + JAVA_OPTS + ["--grpc"],
    schema="monster_test.fbs",
    include="include_test",
)

flatc(
    RUST_OPTS,
    schema="monster_test.fbs",
    include="include_test",
    prefix="monster_test",
    data="monsterdata_test.json",
)

flatc(
    RUST_SERIALIZE_OPTS,
    schema="monster_test.fbs",
    include="include_test",
    prefix="monster_test_serialize",
    data="monsterdata_test.json",
)

flatc(
    options=BASE_OPTS + ["--python", "--grpc"],
    schema="monster_test.fbs",
    include="include_test",
    data="monsterdata_test.json",
)

flatc(
    options=BASE_OPTS + ["--python", "--gen-onefile"],
    schema="monster_test.fbs",
    include="include_test",
    data="monsterdata_test.json",
)

flatc(
    PROTO_OPTS,
    schema="prototest/test.proto",
)

# The --proto goldens tests/proto_test.cpp compares against, with the commands
# tests/prototest/GenerateProtoGoldens.sh runs. flatc names its output after
# the .proto file, so each is generated on its own and renamed.
prototest_path = Path(tests_path, "prototest")
SUFFIX_OPTS = ["--proto-namespace-suffix", "test_namespace_suffix"]
for golden, options in [
    ("test_include", []),
    ("test", ["--gen-all"]),
    ("test_union_include", ["--oneof-union"]),
    ("test_union", ["--gen-all", "--oneof-union"]),
    ("test_suffix", ["--gen-all"] + SUFFIX_OPTS),
    ("test_union_suffix", ["--gen-all"] + SUFFIX_OPTS + ["--oneof-union"]),
]:
  for keep_id, suffix in [([], ""), (["--keep-proto-id"], "_id")]:
    flatc(
        PROTO_OPTS + keep_id + options, schema="test.proto", cwd=prototest_path
    )
    os.replace(
        Path(prototest_path, "test.fbs"),
        Path(prototest_path, f"{golden}{suffix}.golden.fbs"),
    )

# For Rust we currently generate two independent schemas, with namespace_test2
# duplicating the types in namespace_test1
flatc(
    RUST_OPTS + CS_OPTS,
    prefix="namespace_test",
    schema=namespace_test_schemas,
)

# The other languages the removed tests/generate_code.sh generated these in.
# JavaTest.java and KotlinTest.sh compile the Java and Kotlin.
flatc(
    NO_INCL_OPTS
    + JAVA_OPTS
    + KOTLIN_OPTS
    + PHP_OPTS
    + DART_OPTS
    + LOBSTER_OPTS
    + ["--python"],
    prefix="namespace_test",
    schema=namespace_test_schemas,
)

flatc(
    [
        "--cpp",
        "--reflect-names",
        "--no-includes",
        "--gen-mutable",
        "--gen-object-api",
        "--gen-compare",
        "--gen-name-strings",
    ],
    prefix="namespace_test",
    schema=namespace_test_schemas,
)

flatc(
    BASE_OPTS + CPP_OPTS + ["--cpp-ptr-type", "naked"],
    prefix="vector_table_naked_ptr",
    schema="vector_table_naked_ptr.fbs",
)

flatc(
    BASE_OPTS + CPP_OPTS + CS_OPTS + JAVA_OPTS + KOTLIN_OPTS + PHP_OPTS,
    prefix="union_vector",
    schema="union_vector/union_vector.fbs",
)

flatc(
    BASE_OPTS + TS_OPTS,
    cwd=ts_code_gen,
    prefix="union_vector",
    schema="../union_vector/union_vector.fbs",
)

flatc(
    BASE_OPTS + TS_OPTS + ["--gen-name-strings", "--gen-mutable"],
    cwd=ts_code_gen,
    include="../include_test",
    schema="../monster_test.fbs",
)

flatc(
    BASE_OPTS + TS_OPTS + ["-b"],
    cwd=ts_code_gen,
    include="../include_test",
    schema="../monster_test.fbs",
    data="../unicode_test.json",
)

flatc(
    BASE_OPTS + TS_OPTS + ["--gen-name-strings"],
    cwd=ts_code_gen,
    prefix="union_vector",
    schema="../union_vector/union_vector.fbs",
)

flatc(
    RUST_OPTS,
    prefix="include_test1",
    include="include_test",
    schema="include_test/include_test1.fbs",
)

flatc(
    RUST_STANDALONE_OPTS,
    include="include_test",
    schema="include_test/include_test1.fbs",
)

flatc(
    RUST_OPTS,
    prefix="include_test2",
    include="include_test",
    schema="include_test/sub/include_test2.fbs",
)

flatc(
    RUST_STANDALONE_OPTS,
    include="include_test",
    schema="include_test/sub/include_test2.fbs",
)

flatc(
    BINARY_OPTS + ["--bfbs-filenames", str(tests_path)],
    include="include_test",
    schema="monster_test.fbs",
)

# Generate the annotated binary of the monster_test binary schema.
flatc_annotate(
    schema="../reflection/reflection.fbs",
    file="monster_test.bfbs",
    include="include_test",
)

flatc_annotate(
    schema="monster_test.fbs",
    file="monsterdata_test.mon",
    include="include_test",
)

flatc(
    CPP_OPTS
    + NO_INCL_OPTS
    + [
        "--bfbs-comments",
        "--bfbs-builtins",
        "--bfbs-gen-embed",
        "--bfbs-filenames",
        str(tests_path),
    ],
    include="include_test",
    schema="monster_test.fbs",
)

flatc(
    BINARY_OPTS + ["--bfbs-filenames", str(tests_path)],
    include="include_test",
    schema="arrays_test.fbs",
)

flatc(
    ["--jsonschema", "--schema"],
    include="include_test",
    schema="monster_test.fbs",
)

if not args.skip_monster_extra:
  flatc(
      CPP_OPTS + CS_OPTS + NO_INCL_OPTS + JAVA_OPTS + KOTLIN_OPTS + PYTHON_OPTS,
      schema="monster_extra.fbs",
      data="monsterdata_extra.json",
  )

  flatc(
      DART_OBJECT_API_OPTS,
      schema="monster_extra.fbs",
  )

flatc(
    CPP_OPTS
    + CS_OPTS
    + NO_INCL_OPTS
    + JAVA_OPTS
    + ["--jsonschema", "--scoped-enums"],
    schema="arrays_test.fbs",
)

flatc(
    [
        "--cpp",
        "--gen-compare",
        "--gen-mutable",
        "--gen-object-api",
        "--reflect-names",
    ],
    schema="native_type_test.fbs",
)

flatc(
    [
        "--cpp",
        "--gen-mutable",
        "--gen-compare",
        "--gen-object-api",
        "--reflect-names",
    ],
    schema="native_inline_table_test.fbs",
)

flatc(
    [
        "--cpp",
        "--gen-compare",
        "--gen-mutable",
        "--gen-object-api",
        "--reflect-names",
    ],
    schema="cross_namespace_pack_test.fbs",
)

flatc(
    [
        "--cpp",
        "--gen-compare",
        "--gen-mutable",
        "--gen-object-api",
        "--reflect-names",
        "--cpp-field-case-style",
        "lower",
    ],
    schema="union_vector_field_case_test.fbs",
)

flatc(
    RUST_OPTS,
    prefix="arrays_test",
    schema="arrays_test.fbs",
)

flatc(
    RUST_OPTS,
    prefix="rust_namer_test",
    schema="rust_namer_test.fbs",
)

flatc(
    BASE_OPTS + PYTHON_OPTS,
    schema="arrays_test.fbs",
)


flatc(
    BASE_OPTS + PYTHON_OPTS,
    schema="nested_union_test.fbs",
)

# The same command tests/PythonTest.sh runs before the Python tests.
flatc(
    [
        "-p",
        "--grpc",
        "--grpc-python-typed-handlers",
        "--python-typing",
        "--no-python-gen-numpy",
        "--gen-onefile",
    ],
    schema="service_test.fbs",
    include="include_test",
)

flatc(
    ["--python", "--gen-object-api"],
    schema="union_name_test.fbs",
)

flatc(
    NO_INCL_OPTS + CPP_OPTS,
    schema="default_vectors_strings_test.fbs",
)

# Optional Scalars
optional_scalars_schema = "optional_scalars.fbs"
flatc(["--java", "--kotlin", "--lobster"], schema=optional_scalars_schema)
flatc(TS_OPTS, cwd=ts_code_gen, schema="../optional_scalars.fbs")

# The schema tests/ts/JavaScriptRequiredStringTest.js reads.
flatc(TS_OPTS, cwd=ts_code_gen, schema="../required_strings.fbs")

flatc(
    ["--csharp", "--python", "--gen-object-api"], schema=optional_scalars_schema
)

flatc(RUST_OPTS, prefix="optional_scalars", schema=optional_scalars_schema)

# Same schema with --rust-object-api-hashable-floats, so the OrderedFloat-wrapped
# Object API (which lets *T structs derive Eq/Hash on float fields) is exercised
# by the regen-diff gate and kept compiling across upstream merges. optional_scalars
# has just/optional/defaulted f32 and f64 fields, covering every float code path
# the flag touches. See tests/rust_usage_test/tests/optional_scalars_ordered_floats_test.rs.
flatc(
    RUST_OPTS + ["--rust-object-api-hashable-floats"],
    prefix="optional_scalars_ordered_floats",
    schema=optional_scalars_schema,
)

flatc(NO_INCL_OPTS + CPP_OPTS, schema=optional_scalars_schema)

# JSON Schema for the same schema. Each `= null` field must admit JSON null as
# well as its own type -- the JSON parser reads null as "not present" for
# exactly those fields -- while every other scalar keeps rejecting null.
flatc(["--jsonschema"], schema=optional_scalars_schema)

# A schema with no root_type still gets its definitions, just no top-level
# $ref. This one also has a union, so it pins the `type`/`type_type` pairing.
flatc(["--jsonschema"], schema="keyword_test.fbs")

# map<K, V> is a JSON object keyed by the map keys, set<K> an array of the
# keys; neither exposes the generated entry tables.
flatc(["--jsonschema"], schema="map_set_test.fbs")

# json_* validation attributes on every kind of field, one keyword each.
flatc(["--jsonschema"], schema="jsonschema_validation_test.fbs")

# Every opt-in JSON Schema option at once: draft 2020-12, cross-file refs
# (monster_test's include_test types are referred to in their own files'
# schemas, not copied), defaults, and 64-bit integers as number or string.
JSONSCHEMA_ALL_OPTS = [
    "--jsonschema",
    "--jsonschema-2020-12",
    "--jsonschema-cross-file-refs",
    "--jsonschema-defaults",
    "--json-int64-as-string",
]
flatc(
    JSONSCHEMA_ALL_OPTS,
    include="include_test",
    schema="monster_test.fbs",
    prefix="jsonschema_options",
)
flatc(
    JSONSCHEMA_ALL_OPTS,
    include="include_test",
    schema="include_test/include_test1.fbs",
    prefix="jsonschema_options",
)
flatc(
    JSONSCHEMA_ALL_OPTS,
    include="include_test",
    schema="include_test/sub/include_test2.fbs",
    prefix="jsonschema_options",
)

# Go canonical JSON methods (--go-json), committed so a change to what the
# generator writes is reviewed; GoTest.sh compiles and tests the same code
# (tests/go_canonical_json_test) against flatc and schema reflection.
flatc(
    GO_OPTS + ["--go-json", "--json-int64-as-string"],
    schema=["canonical_json_test.fbs", "canonical_json_include.fbs"],
    prefix="go_json",
)
flatc(
    JSONSCHEMA_ALL_OPTS,
    schema=["canonical_json_test.fbs", "canonical_json_include.fbs"],
    prefix="jsonschema_options",
)
# Its edge cases too: empty union, bit_flags map keys, null map values,
# struct map values, 64-bit enums and the float ranges.
flatc(
    GO_OPTS + ["--go-json", "--json-int64-as-string"],
    schema=["canonical_json_edge.fbs", "canonical_json_edge_value.fbs"],
    prefix="go_json",
)
flatc(
    JSONSCHEMA_ALL_OPTS,
    schema=["canonical_json_edge.fbs", "canonical_json_edge_value.fbs"],
    prefix="jsonschema_options",
)

# Type / field collsion
type_field_collsion_schema = "type_field_collsion.fbs"

flatc(["--csharp", "--gen-object-api"], schema=type_field_collsion_schema)

# Union / value collision
flatc(
    CS_OPTS + ["--gen-object-api", "--gen-onefile"],
    prefix="union_value_collsion",
    schema="union_value_collision.fbs",
)

# Generate string/vector default code for tests
flatc(RUST_OPTS, prefix="more_defaults", schema="more_defaults.fbs")

# Generate exact float default code for Rust tests
flatc(RUST_STANDALONE_OPTS, schema="rust_float_defaults_test.fbs")

# Single-file output of a schema with an include. The schema path needs a
# directory part, otherwise flatc records no declaration file and references to
# included definitions are never written as cross-file paths.
flatc(
    RUST_STANDALONE_OPTS + ["--rust-serialize"],
    include="rust_gen_all_test",
    schema="rust_gen_all_test/rust_gen_all_test.fbs",
)

# Fixed-size arrays longer than serde implements its traits for.
flatc(
    RUST_STANDALONE_OPTS + ["--rust-serialize"],
    schema="rust_serde_array_test.fbs",
)

# The object API of map and set fields. Raw floats are left off on purpose, so
# that float map values are OrderedFloat.
flatc(
    BASE_OPTS + ["--rust", "--gen-name-strings", "--rust-serialize"],
    schema="rust_map_set_test.fbs",
)

# map and set entry tables across includes, without --gen-all: the including
# schema's output has to name the entry tables the included ones declare, and
# the C++ headers of two schemas that declare the same one have to compile
# together.
MAP_ENTRY_INCLUDE_SCHEMAS = [
    "map_entry_include_test/map_entry_base.fbs",
    "map_entry_include_test/map_entry_sibling.fbs",
    "map_entry_include_test/map_entry_include_test.fbs",
]
flatc(
    BASE_OPTS + ["--rust", "--gen-name-strings", "--rust-serialize"],
    schema=MAP_ENTRY_INCLUDE_SCHEMAS,
)
flatc(
    BASE_OPTS + ["--cpp", "--gen-compare"],
    prefix="map_entry_include_test",
    schema=MAP_ENTRY_INCLUDE_SCHEMAS,
)

# Generate the schema evolution tests
flatc(
    CPP_OPTS + ["--scoped-enums"],
    prefix="evolution_test",
    schema=glob(tests_path, "evolution_test/evolution_v*.fbs"),
)

# Generate the keywords tests
flatc(BASE_OPTS + CS_OPTS, schema="keyword_test.fbs")
flatc(RUST_OPTS, prefix="keyword_test", schema="keyword_test.fbs")
flatc(
    BASE_OPTS + CS_OPTS + ["--cs-global-alias", "--gen-onefile"],
    prefix="nested_namespace_test",
    schema=glob(tests_path, "nested_namespace_test/nested_namespace_test*.fbs"),
)
flatc(BASE_OPTS + DART_OPTS, prefix="../dart/test/", schema="keyword_test.fbs")

# Field key lookup with default value test
dictionary_lookup_schema = "dictionary_lookup.fbs"
flatc(["--java", "--kotlin"], schema=dictionary_lookup_schema)

# --cpp-minify-enums
flatc(
    ["--cpp", "--cpp-minify-enums"],
    prefix="minified_enums",
    schema="minified_enums/enums.fbs",
)

# Swift Tests
swift_prefix = "swift/Tests/Flatbuffers"
flatc(
    SWIFT_OPTS + BASE_OPTS + ["--grpc"],
    schema="monster_test.fbs",
    include="include_test",
    prefix=swift_prefix,
)

flatc(
    SWIFT_OPTS + BASE_OPTS,
    schema="arrays_test.fbs",
    prefix=swift_prefix,
)

flatc(
    SWIFT_OPTS + BASE_OPTS,
    schema="union_vector/union_vector.fbs",
    prefix=swift_prefix,
)
flatc(SWIFT_OPTS, schema="optional_scalars.fbs", prefix=swift_prefix)
flatc(SWIFT_OPTS, schema="vector_has_test.fbs", prefix=swift_prefix)
flatc(SWIFT_OPTS, schema="nan_inf_test.fbs", prefix=swift_prefix)
flatc(
    SWIFT_OPTS + ["--gen-object-api"],
    schema="more_defaults.fbs",
    prefix=swift_prefix,
)
flatc(
    SWIFT_OPTS + BASE_OPTS,
    schema="MutatingBool.fbs",
    prefix=swift_prefix,
)

# The schema tests/swift/fuzzer/Sources/fuzzer/main.swift fuzzes.
flatc(
    ["--swift", "--gen-json-emit"],
    schema="fuzzer.fbs",
    cwd=Path(tests_path, "swift/fuzzer/Sources/fuzzer"),
)

flatc(
    SWIFT_OPTS_CODE_GEN + BASE_OPTS + ["--grpc", "--swift-implementation-only"],
    schema="test_import.fbs",
    cwd=swift_code_gen,
)

flatc(
    SWIFT_OPTS_CODE_GEN + NO_INCL_OPTS + ["--grpc"],
    schema="test_no_include.fbs",
    cwd=swift_code_gen,
)

flatc(
    SWIFT_OPTS_CODE_GEN + BASE_OPTS,
    schema="empty_vtable.fbs",
    cwd=swift_code_gen,
    prefix="../../Tests/Flatbuffers/",
)

# Swift Wasm Tests
swift_Wasm_prefix = "swift/Wasm.tests/Tests/FlatBuffers.Test.Swift.WasmTests"
flatc(
    SWIFT_OPTS + BASE_OPTS,
    schema="monster_test.fbs",
    include="include_test",
    prefix=swift_Wasm_prefix,
)

# Nim Tests
NIM_OPTS = BASE_OPTS + ["--nim"]
flatc(NIM_OPTS, schema="monster_test.fbs", include="include_test")
flatc(NIM_OPTS, schema="optional_scalars.fbs")
flatc(NIM_OPTS, schema="more_defaults.fbs")
flatc(NIM_OPTS, schema="MutatingBool.fbs")

# --filename-suffix and --filename-ext tests
flatc(
    CPP_OPTS + NO_INCL_OPTS + ["--grpc", "--filename-ext", "hpp"],
    include="include_test",
    prefix="monster_test_suffix/ext_only",
    schema="monster_test.fbs",
)
flatc(
    CPP_OPTS + NO_INCL_OPTS + ["--grpc", "--filename-suffix", "_suffix"],
    include="include_test",
    prefix="monster_test_suffix/filesuffix_only",
    schema="monster_test.fbs",
)
flatc(
    CPP_OPTS
    + NO_INCL_OPTS
    + ["--grpc", "--filename-suffix", "_suffix", "--filename-ext", "hpp"],
    include="include_test",
    prefix="monster_test_suffix",
    schema="monster_test.fbs",
)

# Flag c++17 requires Clang6, GCC7, MSVC2017 (_MSC_VER >= 1914) or higher.
cpp_17_prefix = "cpp17/generated_cpp17"
flatc(
    CPP_17_OPTS,
    schema="monster_test.fbs",
    include="include_test",
    prefix=cpp_17_prefix,
)
flatc(
    CPP_17_OPTS,
    schema="optional_scalars.fbs",
    prefix=cpp_17_prefix,
)
flatc(
    CPP_17_OPTS,
    schema="union_vector/union_vector.fbs",
    prefix=cpp_17_prefix,
)

# Private annotations
annotations_test_schema = "private_annotation_test.fbs"

flatc(
    RUST_OPTS + ["--no-leak-private-annotation", "--gen-object-api"],
    prefix="private_annotation_test",
    schema=annotations_test_schema,
)

# Sample files
samples_schema = "monster.fbs"
flatc(
    BASE_OPTS + CPP_OPTS + LOBSTER_OPTS + SWIFT_OPTS,
    schema=samples_schema,
    cwd=samples_path,
)
flatc(
    RUST_OPTS, prefix="rust_generated", schema=samples_schema, cwd=samples_path
)
flatc(
    BINARY_OPTS + ["--bfbs-filenames", str(samples_path)],
    schema=samples_schema,
    cwd=samples_path,
)
# samples/sample_binary.lua requires these.
flatc(
    ["--lua", "--bfbs-filenames", str(samples_path)],
    schema=samples_schema,
    prefix="lua",
    cwd=samples_path,
)
# The command samples/dart_sample.sh runs.
flatc(
    DART_OPTS, schema=samples_schema, prefix="../dart/example", cwd=samples_path
)

# Code that another build regenerates before it compiles it, with that build's
# command, so the committed copy is what the build produces.

# tests/DartTest.sh
flatc(
    DART_OBJECT_API_OPTS,
    schema="monster_test.fbs",
    include="include_test",
    prefix="../dart/test",
)
flatc(
    DART_OBJECT_API_OPTS,
    schema="include_test/include_test1.fbs",
    include="include_test/sub",
    prefix="../dart/test",
)
flatc(
    DART_OBJECT_API_OPTS,
    schema="include_test/sub/include_test2.fbs",
    include="include_test",
    prefix="../dart/test",
)
flatc(
    DART_OBJECT_API_OPTS,
    schema=["./test/enums.fbs", "./test/bool_structs.fbs"],
    prefix="./test",
    cwd=Path(root_path, "dart"),
)

# The Gradle preBuild tasks in android/app/build.gradle.
android_main_path = Path(root_path, "android/app/src/main")
flatc(
    ["--cpp"],
    schema="fbs/animal.fbs",
    prefix="cpp/generated",
    cwd=android_main_path,
)
flatc(
    ["--kotlin"],
    schema="fbs/animal.fbs",
    prefix="java/generated",
    cwd=android_main_path,
)

# compile_schema_for_test in CMakeLists.txt, which writes into tests/ only
# in an in-source build. Bazel compiles the committed copies.
flatc(
    CPP_TEST_OPTS + ["--bfbs-gen-embed"],
    prefix="64bit",
    schema="64bit/test_64bit.fbs",
)
flatc(
    CPP_TEST_OPTS,
    prefix="64bit",
    schema="64bit/empty_force_align.fbs",
)
flatc(
    CPP_TEST_OPTS,
    prefix="64bit/evolution",
    schema=["64bit/evolution/v1.fbs", "64bit/evolution/v2.fbs"],
)
flatc(
    CPP_TEST_OPTS, prefix="key_field", schema="key_field/key_field_sample.fbs"
)
flatc(
    CPP_TEST_OPTS + ["--scoped-enums"], schema="union_underlying_type_test.fbs"
)

# benchmarks/CMakeLists.txt, with FLATBUFFERS_BUILD_BENCHMARKS.
flatc(
    ["--cpp"],
    schema="cpp/flatbuffers/bench.fbs",
    prefix="cpp/flatbuffers",
    cwd=Path(root_path, "benchmarks"),
)

# Reflection

# Skip generating the reflection if told too, as we run this script after
# building flatc which uses the reflection_generated.h itself.
if not args.skip_gen_reflection:
  # C++ Reflection
  flatc_reflection(
      ["-c", "--cpp-std", "c++0x"],
      "include/flatbuffers",
      "reflection_generated.h",
  )
else:
  note_unwritten("include/flatbuffers/reflection_generated.h")

# Python Reflection
flatc_reflection(["-p"], "python/flatbuffers", "reflection")

# Java Reflection
flatc_reflection(
    ["-j", "--java-package-prefix", "com.google.flatbuffers"],
    "java/src/main/java",
    "com/google/flatbuffers/reflection",
)

# Rust Reflection, compiled by the flatbuffers-reflection crate. Formatted below
# with that crate's edition.
flatc_reflection(["--rust"], "rust/reflection/src", "reflection_generated.rs")

# Annotation


def flatc_annotate(schema, include=None, data=None, cwd=tests_path):
  cmd = [str(flatc_path)]
  if include:
    cmd += ["-I"] + [include]
  cmd += ["--annotate", schema]
  if data:
    cmd += [data] if isinstance(data, str) else data
  subprocess.run(cmd, cwd=str(cwd), check=True)


flatc_annotate(
    schema="monster_test.fbs",
    include="include_test",
    data="monsterdata_test.mon",
)

# Run the generate_grpc_examples script
generate_grpc_examples.GenerateGRPCExamples()


# Post-generation formatting: run each language's canonical formatter over the
# generated corpus so committed code is consistently formatted. This keeps
# regenerations idempotent and eliminates whitespace-only churn that otherwise
# shows up as noise (or conflicts) on every codegen change. Each formatter is
# optional: if the tool isn't installed the step is skipped with a note, so the
# script still works in minimal environments.
def format_generated_code():
  def have(tool):
    return shutil.which(tool) is not None

  def run_chunked(cmd, files, max_chars=8000):
    # Hand subprocess the tool's resolved path rather than its bare name.
    # shutil.which and CreateProcess do not agree on Windows: which() will
    # happily return a match that CreateProcess cannot launch, and when
    # CreateProcess fails to resolve the program it falls back to treating the
    # entire command line as a filename. With a long file list that surfaces as
    # WinError 206 ("The filename or extension is too long") rather than a
    # plain not-found -- and since it is an exception, not a non-zero exit, it
    # aborted this whole function at the first formatter. gofmt and prettier
    # then never ran, so the Go corpus stayed unformatted and the regen gate
    # reported a diff whose stated cause (a stale generator) was not the real
    # one.
    exe = shutil.which(cmd[0]) or cmd[0]
    cmd = [exe] + cmd[1:]

    # Chunk by command-line *length*, not by file count. The limit that
    # actually binds is the 32767-character cap on a Windows command line, and
    # path lengths vary too much for a fixed count to bound it either safely or
    # efficiently.
    def run_batch(batch):
      # flush=True on every print in this function, deliberately. Python block
      # buffers stdout when it is a pipe, which CI always is, so a batch that
      # dies or hangs takes its own progress output down with it -- that is why
      # the first Windows failure here surfaced as a traceback with no [format]
      # lines before it, and why the hang that followed was invisible. An
      # unflushed diagnostic is no diagnostic.
      print(
          f"[format] {cmd[0]} <- {len(batch)} file(s)",
          flush=True,
      )
      try:
        # stdin is closed, never inherited. On Windows several of these tools
        # resolve to a .cmd shim, which CreateProcess runs through cmd.exe; a
        # shim that decides to prompt then blocks forever on a runner where
        # nobody can answer. The timeout is the backstop for anything else
        # that wedges -- a formatter that hangs should fail this step in
        # minutes with a name attached, not sit on the job's whole budget.
        proc = subprocess.run(
            cmd + batch,
            check=False,
            stdin=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
            timeout=300,
        )
        # A formatter that exits non-zero has silently not formatted, and the
        # only downstream symptom is a regen diff that blames the generator.
        # Not fatal -- let the diff gate be the judge -- but never silent.
        if proc.returncode != 0:
          print(
              f"[format] WARNING: {cmd[0]} exited {proc.returncode} "
              f"on {len(batch)} file(s)",
              flush=True,
          )
        if proc.stderr and proc.stderr.strip():
          print(proc.stderr.strip()[:4000], flush=True)
      except subprocess.TimeoutExpired:
        print(
            f"[format] ERROR: {cmd[0]!r} timed out after 300s "
            f"on {len(batch)} file(s)",
            flush=True,
        )
        raise
      except OSError as err:
        # Say which formatter could not be launched. Without this the only
        # symptom is a later regen diff blaming the generator.
        print(
            f"[format] ERROR: could not run {cmd[0]!r} "
            f"on {len(batch)} file(s): {err}",
            flush=True,
        )
        raise

    base = sum(len(part) + 3 for part in cmd)
    batch, size = [], base
    for f in files:
      need = len(str(f)) + 3
      if batch and size + need > max_chars:
        run_batch(batch)
        batch, size = [], base
      batch.append(f)
      size += need
    if batch:
      run_batch(batch)

  tests = Path(tests_path)

  # Dependency trees and build output are never generated code, and must be
  # excluded explicitly rather than left to the glob.
  #
  # `**` skips symlinked directories, so on Linux and macOS -- where pnpm
  # builds node_modules out of symlinks -- tests/ts/node_modules is invisible
  # and the TS glob returns the 167 real files. Windows pnpm materializes the
  # same tree as junctions, which Python treats as ordinary directories, so
  # there the glob descended into it and returned tens of thousands. That is
  # what wedged the Windows regen job: ~3800 formatter invocations, each a
  # fresh process, with the batches visibly shrinking as the node_modules
  # paths grew longer. It never hung -- it was doing pointless work for half
  # an hour, and would have reformatted vendored sources as a side effect.
  skip_dirs = {"node_modules", "target", "dist", ".git"}

  def sources(path, pattern):
    files = [
        f
        for f in glob(path, pattern)
        if not skip_dirs.intersection(Path(f).parts)
    ]
    # Hand the formatters LF no matter how the tree was checked out.
    #
    # gofmt's doc-comment normalization does not fire on CRLF input: given
    # `/// x` it produces `// / x` from LF and leaves the line untouched from
    # CRLF. Windows checkouts are CRLF by default, so the same gofmt binary
    # silently produced a different corpus there and the regen gate failed on
    # a real content difference it could not attribute to anything.
    #
    # Doing it here rather than relying on .gitattributes keeps the guarantee
    # inside the script, where it can be verified, instead of depending on a
    # checkout setting. Git stores these blobs with LF either way, so this only
    # ever reverses a checkout-time conversion.
    for f in files:
      raw = Path(f).read_bytes()
      if b"\r\n" in raw:
        Path(f).write_bytes(raw.replace(b"\r\n", b"\n"))
    return files

  # NOTE: C++ is intentionally NOT run through clang-format here. clang-format
  # output varies significantly across major versions, which would make the
  # regen-diff CI gate (check_generate_code.py) non-deterministic unless every
  # environment pinned the exact same clang-format. flatc already emits cleanly
  # formatted C++, so we leave it as-is. The formatters used below (gofmt,
  # rustfmt, prettier) are stable/pinnable across the toolchains CI installs.

  # Rust generated modules, under every root this script writes Rust into.
  # Each file is formatted with the edition of the nearest enclosing crate, so
  # `cargo fmt` in that crate agrees with what is committed; editions differ
  # in style (2024 is not 2018). Files outside any crate, like the shared test
  # corpus, use 2018.
  def rust_edition(path):
    for parent in Path(path).parents:
      manifest = Path(parent, "Cargo.toml")
      if manifest.is_file():
        found = re.search(
            r'^edition\s*=\s*"(\d+)"', manifest.read_text(), re.MULTILINE
        )
        if found:
          return found.group(1)
      if parent == root_path:
        break
    return "2018"

  if have("rustfmt"):
    by_edition = {}
    # The reflection module is generated into a scratch directory, then moved
    # into the crate, so its final location is listed here.
    for f in sorted({
        f
        for d in (*rust_output_dirs, Path(root_path, "rust/reflection/src"))
        for f in sources(d, "**/*_generated.rs")
    }):
      by_edition.setdefault(rust_edition(f), []).append(f)
    for edition, rs in sorted(by_edition.items()):
      run_chunked(["rustfmt", "--edition", edition], rs)
      print(
          f"[format] rustfmt --edition {edition}: {len(rs)} Rust files",
          flush=True,
      )
  else:
    print("[format] rustfmt not found; skipping Rust", flush=True)

  # Go generated code (no _generated suffix; gofmt is idempotent and safe).
  # examples/ is included because its generated code sits beside hand-written
  # programs that people read and copy.
  if have("gofmt"):
    go = sources(tests, "**/*.go") + sources(examples_path, "**/*.go")
    if go:
      run_chunked(["gofmt", "-w"], go)
    print(f"[format] gofmt: {len(go)} Go files", flush=True)
  else:
    print("[format] gofmt not found; skipping Go", flush=True)

  # TypeScript generated code (prettier via npx).
  if have("npx"):
    ts = sources(Path(tests, "ts"), "**/*.ts")
    if ts:
      run_chunked(
          ["npx", "--no-install", "prettier", "--write", "--log-level", "warn"],
          ts,
      )
    print(f"[format] prettier: {len(ts)} TS files", flush=True)
  else:
    print("[format] npx not found; skipping TypeScript", flush=True)

  # Python generated code (optional).
  if have("black"):
    py = glob(tests, "**/*.py")
    if py:
      run_chunked(["black", "-q"], py)
    print(f"[format] black: {len(py)} Python files", flush=True)
  else:
    print("[format] black not found; skipping Python", flush=True)


format_generated_code()

# Goldens last, so a failure here leaves everything above complete and
# formatted. Its own process: it imports scripts/util.py under another name.
subprocess.run(
    [sys.executable, str(Path(root_path, "goldens", "generate_goldens.py"))]
    + sys.argv[1:],
    check=True,
)
