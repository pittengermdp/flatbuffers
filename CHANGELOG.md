# Flatbuffers Change Log

All major or breaking changes will be documented in this file, as well as any
new features that should be highlighted. Minor fixes or improvements are not
necessarily listed.

## [Unreleased]

* [Go] **Breaking:** the gRPC codec `flatbuffers.FlatbuffersCodec` is now
  `flatbuffers.GRPCCodec` (the old name repeated the package name, which the strict lint
  config rejects). Change `flatbuffers.FlatbuffersCodec{}` to `flatbuffers.GRPCCodec{}`.
* [Go][gRPC] The generated server handlers return the error of a service method wrapped
  with the method's name, `Service.Method: `, as the strict lint config (`wrapcheck`)
  requires. A client still receives the same status code and status details, but the
  message of the status gains the prefix and, when the method returned a gRPC status
  error, the text grpc-go adds for a wrapped status (`Greeter.SayHello: rpc error:
  code = NotFound desc = no such greeting` where it was `no such greeting`). A client
  that compares the message should compare the code instead.
* [TS/JS][FlexBuffers] Adding a typed array or `DataView` writes only the bytes the view
  covers. It wrote the whole backing `ArrayBuffer`, so a `subarray` or a pooled Node
  `Buffer` put unrelated memory into the blob.
* [Bazel][TS] `flatbuffer_ts_library` and `//ts:flatbuffers` build again, also from a
  project that depends on the module. The module's TypeScript compiler repository is now
  `flatbuffers_npm_typescript`.
* Dependencies, build tools and CI actions moved to current releases.
* [Rust][FlexBuffers] **Breaking:** `flexbuffers` uses `bitflags` 2 and `num_enum` 0.7:
  `BuilderOptions` follows the bitflags 2 API, the `TryFrom<u8>` error type of `BitWidth`
  and `FlexBufferType` changed, and the crate needs Rust 1.71 or later.
* [Kotlin] **Breaking:** the `macosX64` target is gone (Kotlin 2.5 does not compile it).
  Building needs JDK 17 or later.
* [C++] The benchmarks need C++17 and CMake 3.16.
* [Go] The gRPC greeter example needs Go 1.26.
* [Java] `flatbuffers-java-grpc` builds against the runtime in `java/`, so install that
  first: it is not on Maven Central at this version.
* [Bazel] **Breaking:** module dependencies are current, including `aspect_rules_js` 3 and
  `rules_swift` 4, and Bazel 8.0 or later is needed.
* [Bazel] The newer Aspect rules send usage data (module and Bazel versions, OS,
  architecture) to `telemetry.aspect.build` by default. This repository turns that off;
  a project that depends on the module can too, with
  `common --repo_env=DO_NOT_TRACK=1` in its `.bazelrc`.
* [Dart] `Int8ListReader` returns signed values when `lazy` is true, which is the default:
  a stored -1 read back as 255.

## [0.5.11] (December 8 2026)

* [Rust] Generated code is silent under `clippy::all`, `pedantic` and `nursery` on
  nightly-2026-12-07 when it is part of a library's public API, and carries fewer
  lint `allow` attributes. It uses standard-library APIs stabilized up to Rust 1.87
  (tested on 1.99.0).
* [Rust] **Breaking:** the unused `pub enum <Type>Offset {}` declarations are gone.
* [Rust] **Breaking:** union accessors of a field whose name ends in `_` use a single
  underscore (`type__as_x` is now `type_as_x`).
* [Rust] **Breaking:** the `<file>_ns` alias imports and the `use super::*` of
  `--rust-module-root-file` output are gone; paths are written out where used.
* [Rust] **Breaking:** deserializing a `bit_flags` value that does not fit its
  underlying type is now an error.
* [Rust] Single-file output with `--gen-all` compiles: included definitions are
  named by their path in the same file, not by `crate::<include>_generated`.
* [Rust] `--rust-serialize --gen-object-api` compiles for fixed-size arrays longer
  than 32 elements, through the new `flatbuffers::serde_array` module.
* [Rust] `--gen-object-api` compiles for `map<K, V>` and `set<V>` fields, using
  `flatbuffers::HashMap` and `HashSet` (no `ahash` dependency needed).
* [Rust][Swift][Nim] A `map` value of string, struct or table type is now an
  optional field, as in a hand-written table, and `.bfbs` reflection marks it
  `optional`. **Breaking:** the Rust and Nim `value()` accessors of such an entry
  return an `Option`. Swift reads an absent string value as `nil` instead of
  `"0"`, and a struct value is optional when building an entry.
* [Rust] **Breaking:** the entry types behind `map` and `set` are named in camel
  case (`__Map_string_int_Entry` is now `__MapStringIntEntry`).
* `map` and `set` fields whose types share a name in two namespaces
  (`map<string, X.P>` and `map<string, Y.P>`) no longer share one entry type,
  which typed the second field as the first in every language. **Breaking:** the
  second field now has the type the schema gives it.
* **Breaking:** an entry type is named from the namespace of the map and its key
  and value types alone, so that schemas which do not include each other cannot
  give one name to different entry types. A type from another namespace carries
  it, clash or not (`__Map_string_P_Entry` is now `__Map_string_X_P_Entry`), and
  a type of the global namespace used inside a namespace is marked
  (`__Map_string_global_P_Entry`). Built-in types and types of the map's own
  namespace keep their names. JSON Schema definitions are renamed with them.
* The entry of a `map` value referenced before its declaration (`X.P`) no longer
  has a `.` in its name (`__Map_string_X.P_Entry`), which did not compile.
* [C++] Headers of two schemas that declare the same entry type can be included
  together.
* [Rust] Output without `--gen-all` names a `map` or `set` entry type declared by
  an included schema by its `crate::<include>_generated` path. Entry types of one
  name in different namespaces are no longer numbered (`__MapStringIntEntry2` is
  now `__MapStringIntEntry`). `.bfbs` reflection records the declaring file of
  entry types.

## [0.5.10] (November 12 2026)

* [Rust] The `flatbuffers`, `flexbuffers` and `flatbuffers-reflection` crates are versioned
  `<upstream>+liftnet.<fork>`, in this release `25.12.19+liftnet.0.5.10`: the newest upstream release
  this fork contains, with the fork's own version as build metadata. Advisory scanners compare
  the part before `+`, so they no longer report upstream fixes the fork already has (for example
  GHSA-gx73-2498-r55c, GHSA-3jch-9qgp-4844 and GHSA-c9h5-hf8r-m97x) as missing.
  `scripts/release.sh` writes this form; raise `upstream_base` in it when upstream-sync merges a
  newer upstream release.
* [Swift] swift-log is capped below 1.17.0, whose `@nonexhaustive` enum the Swift 6.2 CI
  toolchain rejects, as swift-crypto already was

## [0.5.9] (October 12 2026)

Rolls up the fixes merged since 0.5.8: reflection (`Verify`, `CopyTable`, `ResizeContext`,
`SetString`, wide union types, 64-bit buffers), the binary annotator, Go/Rust/JSON/text/bfbs
generator fixes, clippy-clean Rust runtimes and test crates, a stricter regeneration gate,
and CI fixes (Android, Kotlin, Rust).

* [C++] Reflection `Verify` checks offsets, unions, required/deprecated fields, struct alignment and
  64-bit buffers; `CopyTable`/`ResizeContext` handle unions and vectors of unions, `SetString` shrinks
  from its tail
* [C++] Read, print, parse and verify a union's `_type` at its underlying width (mini reflection,
  JSON, text, bfbs, `GetAnyField`/`SetAnyField`)
* [C++] Binary annotator: annotate each vtable slot once, skip absent deprecated required fields,
  read unions by value and without types
* [C++] `ForceVectorAlignment64` accepts an empty vector; Object API `Pack()` serializes offset64
  fields first; `--gen-compare` treats NaN as equal to NaN
* [Go] Give field parameters an `Arg_` role so a field named `builder` compiles
* [Rust] Generated code and the runtimes are clippy-clean under default lints
* [gRPC] Valid typed Python stubs for streaming requests
* Regeneration gate fails on orphaned and untracked generated files

## [0.5.0] (July 2 2026)

First release under the fork's own unified version line. The project previously
carried a split identity (git tags `v0.4.x`, C++ `base.h` `25.12.19`, Rust crates
`25.12.27` / `0.1.0`); every artifact now reports **0.5.0**.

* Unify all version identities — `base.h`, `CMake/Version.cmake`, and every language
  package manifest (npm, Cargo, Bazel, CocoaPods, Maven, NuGet, PyPI, Dart) — onto `0.5.0`
* [C++] Fix `flattests` clean build: wire `map_set_test.fbs` into `compile_schema_for_test`
  (the map/set test header was previously neither committed nor generated)
* [Rust] Pass `--rust-object-api-raw-floats` for the standard generated corpus in
  `generate_code.py`, restoring the regen-diff gate after the hashable-floats default flip

## [25.12.19] (December 19 2025)(https://github.com/google/flatbuffers/releases/tag/v25.12.19)

* [C++] Default emptry vector support (#8870)
* [C++] Add --gen-absl-hash option (#8868)
* [Kotlin] Upgrade to MacOS 15 (#8845)
* [C++] Fix vector of table with naked ptrs (#8830)
* [Python] Optimize Offset/Pad/Prep (#8808)
* Implement `--file-names-only` (#8788)
* [C++] Fix size verifer (#8740)

## [25.9.23] (September 23 2025)(https://github.com/google/flatbuffers/releases/tag/v25.9.23)

* flatc: `--grpc-callback-api` flag generates C++ gRPC Callback API server `CallbackService` skeletons AND client native callback/async stubs (unary + all streaming reactor forms) (opt-in, non-breaking, issue #8596).
* Swift - Adds new API to reduce memory copying within swift (#8484)
* Rust - Support Rust edition 2024 (#8638)
* [C++] - Use the Google Style for clang-format without exceptions (#8706)

## [25.2.10] (February 10 2025)(https://github.com/google/flatbuffers/releases/tag/v25.2.10)

* Removed the old documentation pages. The new one is live at https://flatbuffers.dev
* Swift version 6.0 support (#8414)

## [25.1.24] (January 24 2025)(https://github.com/google/flatbuffers/releases/tag/v25.1.24)

* Mostly related to bazel build support.
* Min bazel supported is now 7 or higher, as WORKSPACE files are removed (#8509)
* Minor C++ codegen fix removing extra semicolon (#8488)

## [25.1.21] (January 21 2025)(https://github.com/google/flatbuffers/releases/tag/v25.1.21)

* Rust Full Reflection (#8102)
* Mostly documentation updates hosted at https://flatbuffers.dev

## [24.3.25] (March 25 2024)(https://github.com/google/flatbuffers/releases/tag/v24.3.25)

* Fixed license metadata parsing (#8253)
* [C++] Allow string_view in `LookUpByKey` in addition to null-terminated c-style strings (#8203)

## [24.3.7] (March 7 2024)(https://github.com/google/flatbuffers/releases/tag/v24.3.7)

* Just to fix some of the CI build issues from the 24.3.6 release.

## [24.3.6] (March 6 2024)(https://github.com/google/flatbuffers/releases/tag/v24.3.6)

* Fix typescript object API to allow 0 values for null-default scalars (#7864)

## [23.5.26 (May 26 2023)](https://github.com/google/flatbuffers/releases/tag/v23.5.26)

* Mostly bug fixing for 64-bit support
* Adds support for specifying underling type of unions in C++ and TS/JS (#7954)

## [23.5.9 (May 9 2023)](https://github.com/google/flatbuffers/releases/tag/v23.5.9)

* 64-bit support for C++ (#7935)

## [23.5.8 (May 8 2023)](https://github.com/google/flatbuffers/releases/tag/v23.5.8)

* add key_field to compiled tests
* Add golden language directory
* Rework cmake flatc codegeneration (#7938)
* remove defining generated files in test srcs
* Add binary schema reflection (#7932)
* Migrate from rules_nodejs to rules_js/rules_ts (take 2) (#7928)
* `flat_buffers.dart`: mark const variable finals for internal Dart linters
* fixed some windows warnings (#7929)
* inject no long for FBS generation to remove logs in flattests (#7926)
* Revert "Migrate from rules_nodejs to rules_js/rules_ts (#7923)" (#7927)
* Migrate from rules_nodejs to rules_js/rules_ts (#7923)
* Only generate @kotlin.ExperimentalUnsigned annotation on create*Vector methods having an unsigned array type parameter. (#7881)
* additional check for absl::string_view availability (#7897)
* Optionally generate Python type annotations (#7858)
* Replace deprecated command with environment file (#7921)
* drop glibc from runtime dependencies (#7906)
* Make JSON supporting advanced union features (#7869)
* Allow to use functions from `BuildFlatBuffers.cmake` from a flatbuffers installation installed with CMake. (#7912)
* TS/JS: Use TypeError instead of Error when appropriate (#7910)
* Go: make generated code more compliant to "go fmt" (#7907)
* Support file_identifier in Go (#7904)
* Optionally generate type prefixes and suffixes for python code (#7857)
* Go: add test for FinishWithFileIdentifier (#7905)
* Fix go_sample.sh (#7903)
* [TS/JS] Upgrade dependencies (#7889)
* Add a FileWriter interface (#7821)
* TS/JS: Use minvalue from enum if not found (#7888)
* [CS] Verifier (#7850)
* README.md: PyPI case typo (#7880)
* Update go documentation link to point to root module (#7879)
* use Bool for flatbuffers bool instead of Byte (#7876)
* fix using null string in vector (#7872)
* Add `flatbuffers-64` branch to CI for pushes
* made changes to the rust docs so they would compile. new_with_capacity is deprecated should use with_capacity, get_root_as_monster should be root_as_monster (#7871)
* Adding comment for code clarification (#7856)
* ToCamelCase() when kLowerCamel now converts first char to lower. (#7838)
* Fix help output for --java-checkerframework (#7854)
* Update filename to README.md and improve formatting (#7855)
* Update stale.yml
* Updated remaining usages of LICENSE.txt

## [23.3.3 (Mar 3 2023)](https://github.com/google/flatbuffers/releases/tag/v23.3.3)

* Refactoring of `flatc` generators to use an interface (#7797).

* Removed legacy cmake support and set min to 3.8 (#7801).

## [23.1.21 (Jan 21 2023)](https://github.com/google/flatbuffers/releases/tag/v23.1.20)

* Reworked entry points for Typescript/Javascript and compatibility for single
  file build (#7510)

## [23.1.20 (Jan 20 2023)](https://github.com/google/flatbuffers/releases/tag/v23.1.20)

* Removed go.mod files after some versioning issues were being report (#7780).

## [23.1.4 (Jan 4 2023)](https://github.com/google/flatbuffers/releases/tag/v23.1.4)

* Major release! Just kidding, we are continuing the
  [versioning scheme](https://github.com/google/flatbuffers/wiki/Versioning) of
  using a date to signify releases. This results in the first release of the new
  year to bump the tradition major version field.

* Go minimum version is now 1.19 (#7720) with the addition of Go modules.

* Added CI support for Big Endian regression testing (#7707).

* Fixed `getFullyQualifiedName` in typescript to return name delimited by '.'
  instead of '_' (#7730).

* Fixed the versioning scheme to not include leading zeros which are not
  consistently handled by every package manager. Only the last release
  (12.12.06) should have suffered from this.

## [22.12.06 (Dec 06 2022)](https://github.com/google/flatbuffers/releases/tag/v22.12.06)

* Bug fixing release, no major changes.

## [22.10.25 (Oct 25 2022)](https://github.com/google/flatbuffers/releases/tag/v22.10.25)

* Added Nim language support with generator and runtime libraries (#7534).

## [22.9.29 (Sept 29 2022)](https://github.com/google/flatbuffers/releases/tag/v22.9.29)

* Rust soundness fixes to avoid the crate from bing labelled unsafe (#7518).

## [22.9.24 (Sept 24 2022)](https://github.com/google/flatbuffers/releases/tag/v22.9.24)

* 20 Major releases in a row? Nope, we switched to a new
  [versioning scheme](https://github.com/google/flatbuffers/wiki/Versioning)
  that is based on date.

* Python supports fixed size arrays now (#7529).

* Behavior change in how C++ object API uses `UnPackTo`. The original intent of
  this was to reduce allocations by reusing an existing object to pack data
  into. At some point, this logic started to merge the states of the two objects
  instead of clearing the state of the packee. This change goes back to the
  original intention, the packed object is cleared when getting data packed into
  it (#7527).

* Fixed a bug in C++ alignment that was using `sizeof()` instead of the intended
  `AlignOf()` for structs (#7520).

* C# has an
  [official Nuget package](https://www.nuget.org/packages/Google.FlatBuffers)
  now (#7496).

## 2.0.8 (Aug 29 2022)

* Fix for `--keep-prefix` the was generating the wrong include statements for
  C++ (#7469). The bug was introduced in 2.0.7.

* Added the `Verifier::Options` option struct to allow specifying runtime
  configuration settings for the verifier (#7489). This allows to skip verifying
  nested flatbuffers, a on-by-default change that was introduced in 2.0.7. This
  deprecates the existing `Verifier` constructor, which may be removed in a
  future version.

* Refactor of `tests/test.cpp` that lead to ~10% speedup in compilation of the
  entire project (#7487).

## 2.0.7 (Aug 22 2022)

* This is the first version with an explicit change log, so all the previous
  features will not be listed.

* Verifier now checks that buffers are at least the minimum size required to be
  a flatbuffers (12 bytes). This includes nested flatbuffers, which previously
  could be declared valid at size 0.

* Annotated binaries. Given a flatbuffer binary and a schema (or binary schema)
  one can generate an annotated flatbuffer (.afb) to describe each byte in the
  binary with schema metadata and value.

* First binary schema generator (Lua) to generate Lua code via a .bfbs file.
  This is mostly an implementation detail of flatc internals, but will be slowly
  applied to the other language generators.
