/*
 * Copyright 2014 Google Inc. All rights reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// independent from idl_parser, since this code is not needed for most clients

#include "idl_gen_go.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>

#include "flatbuffers/base.h"
#include "flatbuffers/code_generators.h"
#include "flatbuffers/flatbuffers.h"
#include "flatbuffers/idl.h"
#include "flatbuffers/util.h"
#include "idl_namer.h"

#ifdef _WIN32
#include <direct.h>
#define PATH_SEPARATOR "\\"
#define mkdir(n, m) _mkdir(n)
#else
#include <sys/stat.h>
#define PATH_SEPARATOR "/"
#endif

namespace flatbuffers {

namespace go {

namespace {

// see https://golang.org/ref/spec#Keywords
static std::set<std::string> GoKeywords() {
  return {
      "break",    "default",     "func",   "interface", "select",
      "case",     "defer",       "go",     "map",       "struct",
      "chan",     "else",        "goto",   "package",   "switch",
      "const",    "fallthrough", "if",     "range",     "type",
      "continue", "for",         "import", "return",    "var",
  };
}

static Namer::Config GoDefaultConfig() {
  // Note that the functions with user defined types in the name use
  // upper camel case for all but the user defined type itself, which is keep
  // cased. Despite being a function, we interpret it as a Type.
  return {/*types=*/Case::kKeep,
          /*constants=*/Case::kUnknown,
          /*methods=*/Case::kUpperCamel,
          /*functions=*/Case::kUpperCamel,
          /*fields=*/Case::kUpperCamel,
          /*variables=*/Case::kLowerCamel,
          /*variants=*/Case::kKeep,
          /*enum_variant_seperator=*/"",  // I.e. Concatenate.
          /*escape_keywords=*/Namer::Config::Escape::AfterConvertingCase,
          /*namespaces=*/Case::kKeep,
          /*namespace_seperator=*/"__",
          /*object_prefix=*/"",
          /*object_suffix=*/"T",
          /*keyword_prefix=*/"",
          /*keyword_suffix=*/"_",
          /*keywords_casing=*/Namer::Config::KeywordsCasing::CaseSensitive,
          /*filenames=*/Case::kKeep,
          /*directories=*/Case::kKeep,
          /*output_path=*/"",
          /*filename_suffix=*/"",
          /*filename_extension=*/".go"};
}

// ── Blank lines between statements (GoLintLayout) ─────────────────────
//
// The generator writes function bodies without blank lines. wsl_v5 wants
// one wherever a statement is not "cuddled" with the one above it. Rather
// than placing blank lines in hundreds of templates, GoLintLayout inserts
// them afterwards, on the text the generator writes (tab indented, before
// gofmt, which keeps blank lines). It works one function body at a time,
// tracks the blocks a body opens by their indentation, and decides for each
// statement that starts at its block's indentation whether a blank line must
// come before it. It never removes or edits a line.

bool IsGoWordChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_';
}

bool IsGoSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' ||
         c == '\f';
}

// `s` starts with `word` as a whole word.
bool StartsWithGoWord(const std::string& s, const std::string& word) {
  return s.compare(0, word.size(), word) == 0 &&
         (s.size() == word.size() || !IsGoWordChar(s[word.size()]));
}

bool StartsWithText(const std::string& s, const std::string& prefix) {
  return s.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWithAnyOf(const std::string& s, const char* chars) {
  return !s.empty() && std::string(chars).find(s.back()) != std::string::npos;
}

size_t GoIndent(const std::string& line) {
  size_t n = 0;
  while (n < line.size() && line[n] == '\t') ++n;
  return n;
}

std::string GoStrip(const std::string& s) {
  size_t begin = 0;
  size_t end = s.size();
  while (begin < end && IsGoSpace(s[begin])) ++begin;
  while (end > begin && IsGoSpace(s[end - 1])) --end;
  return s.substr(begin, end - begin);
}

size_t SkipGoSpace(const std::string& s, size_t pos) {
  while (pos < s.size() && IsGoSpace(s[pos])) ++pos;
  return pos;
}

// The end of the identifier starting at `pos`, or npos if none starts there.
size_t ScanGoIdent(const std::string& s, size_t pos) {
  if (pos >= s.size() ||
      !(IsGoWordChar(s[pos]) && !(s[pos] >= '0' && s[pos] <= '9'))) {
    return std::string::npos;
  }
  while (pos < s.size() && IsGoWordChar(s[pos])) ++pos;
  return pos;
}

// `a, b := …`, `x = …`, `n += …` and the other assignment operators: the
// assigned identifiers, or false.
bool MatchGoAssign(const std::string& s, std::vector<std::string>* names) {
  static const char* const kOps[] = {
      ":=", "<<=", ">>=", "+=", "-=", "*=", "/=", "|=", "&=", "="};
  std::vector<std::string> found;
  size_t pos = 0;
  for (;;) {
    const size_t end = ScanGoIdent(s, pos);
    if (end == std::string::npos) return false;
    found.push_back(s.substr(pos, end - pos));
    pos = SkipGoSpace(s, end);
    if (pos < s.size() && s[pos] == ',') {
      pos = SkipGoSpace(s, pos + 1);
      continue;
    }
    break;
  }
  for (const char* op : kOps) {
    if (s.compare(pos, std::string(op).size(), op) == 0) {
      if (names != nullptr) *names = found;
      return true;
    }
  }
  return false;
}

// The length of the run of identifier characters, dots and brackets that
// starts `s`: a selector or index expression such as t_.X or a_[i_].
size_t ScanGoSelector(const std::string& s) {
  size_t pos = 0;
  while (pos < s.size() && (IsGoWordChar(s[pos]) || s[pos] == '.' ||
                            s[pos] == '[' || s[pos] == ']')) {
    ++pos;
  }
  return pos;
}

// `t_.X = …`, `a_[i_] += …`: an assignment to a selector or index.
bool MatchGoSelectorAssign(const std::string& s) {
  size_t pos = ScanGoSelector(s);
  if (pos == 0) return false;
  pos = SkipGoSpace(s, pos);
  for (const char* op : {"+=", "-=", "="}) {
    const size_t n = std::string(op).size();
    if (s.compare(pos, n, op) == 0) {
      return pos + n < s.size() && IsGoSpace(s[pos + n]);
    }
  }
  return false;
}

// `x_++`, `t_.N--`.
bool MatchGoIncDec(const std::string& s) {
  const size_t pos = ScanGoSelector(s);
  return pos > 0 && s.size() == pos + 2 &&
         (s.compare(pos, 2, "++") == 0 || s.compare(pos, 2, "--") == 0);
}

bool IsGoControl(const std::string& s) {
  return StartsWithGoWord(s, "if") || StartsWithGoWord(s, "for") ||
         StartsWithGoWord(s, "switch") || StartsWithGoWord(s, "select");
}

// The keyword `func` at index `pos`, at the start of a word.
bool IsGoFuncAt(const std::string& s, size_t pos) {
  return s.compare(pos, 4, "func") == 0 &&
         (pos == 0 || !IsGoWordChar(s[pos - 1]));
}

// A line ending in `{` that opens a block of statements, rather than a
// composite literal: a control statement, a case, or a function literal.
bool OpensGoStatementBlock(const std::string& s) {
  static const char* const kKeywords[] = {"if",   "for", "switch", "select",
                                          "else", "go",  "defer",  "case"};
  for (const char* keyword : kKeywords) {
    if (StartsWithGoWord(s, keyword)) return true;
  }
  if (StartsWithGoWord(s, "} else") || StartsWithText(s, "default:")) {
    return true;
  }
  // `); err_ != nil {`: the end of an if or for header whose call GoWrap
  // spread over several lines.
  if (StartsWithText(s, ")") && s.back() == '{' &&
      (s.find("; ") != std::string::npos)) {
    return true;
  }
  for (size_t pos = s.find("func"); pos != std::string::npos;
       pos = s.find("func", pos + 1)) {
    if (!IsGoFuncAt(s, pos)) continue;
    if (s.compare(pos, 5, "func(") == 0) return true;
    const size_t open = SkipGoSpace(s, pos + 4);
    if (open >= s.size() || s[open] != '(') continue;
    if (s.empty() || s.back() != '{') continue;
    const size_t close = s.rfind(')', s.size() - 2);
    if (close != std::string::npos && close > open &&
        s.find('{', close) == s.size() - 1) {
      return true;
    }
  }
  return false;
}

enum GoStmtKind {
  kGoControl,
  kGoDecl,
  kGoBranch,
  kGoDefer,
  kGoGo,
  kGoAssign,
  kGoExpr
};

GoStmtKind GoStatementKind(const std::string& s) {
  if (IsGoControl(s)) return kGoControl;
  if (StartsWithGoWord(s, "var") || StartsWithGoWord(s, "const") ||
      StartsWithGoWord(s, "type")) {
    return kGoDecl;
  }
  for (const char* branch :
       {"return", "break", "continue", "goto", "fallthrough"}) {
    if (StartsWithGoWord(s, branch)) return kGoBranch;
  }
  if (StartsWithText(s, "defer ")) return kGoDefer;
  if (StartsWithText(s, "go ")) return kGoGo;
  if (MatchGoAssign(s, nullptr) || MatchGoSelectorAssign(s) ||
      MatchGoIncDec(s)) {
    return kGoAssign;
  }
  return kGoExpr;
}

// The identifiers a statement assigns or declares.
std::vector<std::string> GoAssignedNames(const std::string& s) {
  std::vector<std::string> names;
  if (MatchGoAssign(s, &names)) {
    names.erase(std::remove(names.begin(), names.end(), "_"), names.end());
    return names;
  }
  if (StartsWithText(s, "var") && s.size() > 3 && IsGoSpace(s[3])) {
    const size_t begin = SkipGoSpace(s, 3);
    size_t end = begin;
    while (end < s.size() && IsGoWordChar(s[end])) ++end;
    if (end > begin) return {s.substr(begin, end - begin)};
    return names;
  }
  size_t end = 0;
  while (end < s.size() && IsGoWordChar(s[end])) ++end;
  if (end > 0 && end < s.size() && (s[end] == '.' || s[end] == '[') &&
      MatchGoSelectorAssign(s)) {
    return {s.substr(0, end)};
  }
  return names;
}

// `s` mentions one of `names` as a whole word.
bool UsesGoName(const std::string& s, const std::vector<std::string>& names) {
  for (const std::string& name : names) {
    if (name.empty()) continue;
    for (size_t pos = s.find(name); pos != std::string::npos;
         pos = s.find(name, pos + 1)) {
      const size_t end = pos + name.size();
      if ((pos == 0 || !IsGoWordChar(s[pos - 1])) &&
          (end == s.size() || !IsGoWordChar(s[end]))) {
        return true;
      }
    }
  }
  return false;
}

std::string BeforeBrace(const std::string& s) {
  return s.substr(0, s.find('{'));
}

// The last line of the statement starting at line `i`: the line closing
// what it opens, at its own indentation (an `} else {` continues it).
size_t GoStatementEnd(const std::vector<std::string>& lines, size_t i) {
  const size_t base = GoIndent(lines[i]);
  std::string s = lines[i];
  while (!s.empty() && IsGoSpace(s.back())) s.pop_back();
  if (!EndsWithAnyOf(s, "{([")) return i;
  size_t j = i + 1;
  for (; j < lines.size(); ++j) {
    const std::string t = GoStrip(lines[j]);
    if (t.empty() || GoIndent(lines[j]) != base) continue;
    if (t[0] != '}' && t[0] != ')' && t[0] != ']') continue;
    if (t[0] == '}' && t.back() == '{') continue;  // } else {
    return j;
  }
  return j;
}

struct GoBlock {
  GoBlock(size_t indent_, bool statements_)
      : indent(indent_), statements(statements_) {}
  size_t indent;
  bool statements;   // holds statements, not literal elements or arguments
  size_t count = 0;  // statements so far
  size_t lines = 0;  // non-blank lines so far, nested blocks included
  size_t group = 0;  // statements since the last blank line
  bool has_prev = false;
  GoStmtKind prev_kind = kGoExpr;
  std::string prev_text;
  bool prev_multi = false;
};

// The longest line lll accepts; a tab counts as one column.
const size_t kGoMaxLineLength = 120;

// The index of the parenthesis closing the one at `open`, or npos.
size_t MatchingGoParen(const std::string& s, size_t open) {
  int depth = 0;
  for (size_t i = open; i < s.size(); ++i) {
    if (s[i] == '(') ++depth;
    if (s[i] == ')' && --depth == 0) return i;
  }
  return std::string::npos;
}

// Appends to `out` the top-level function declaration `line`, with its
// parameters one per line if the line is longer than lll accepts:
//
//   func (rcv_ *T) Name(
//   \ta_ A,
//   \tb_ B,
//   ) R {
void WrapGoFuncHeader(const std::string& line, std::vector<std::string>* out) {
  if (line.size() <= kGoMaxLineLength || !StartsWithText(line, "func ") ||
      line.back() != '{') {
    out->push_back(line);
    return;
  }
  size_t pos = 5;
  if (pos < line.size() && line[pos] == '(') {
    pos = MatchingGoParen(line, pos);  // the receiver
    if (pos == std::string::npos) {
      out->push_back(line);
      return;
    }
  }
  const size_t open = line.find('(', pos + 1);
  const size_t close =
      open == std::string::npos ? open : MatchingGoParen(line, open);
  if (close == std::string::npos || close == open + 1) {
    out->push_back(line);
    return;
  }
  out->push_back(line.substr(0, open + 1));
  int depth = 0;
  size_t begin = open + 1;
  for (size_t i = open + 1; i <= close; ++i) {
    const char c = line[i];
    if (c == '(' || c == '[' || c == '{') ++depth;
    if ((c == ')' || c == ']' || c == '}') && i < close) --depth;
    if ((c == ',' && depth == 0) || i == close) {
      out->push_back("\t" + GoStrip(line.substr(begin, i - begin)) + ",");
      begin = i + 1;
    }
  }
  out->push_back(line.substr(close));
}

}  // namespace

std::string GoLintLayout(const std::string& code) {
  std::vector<std::string> lines;
  for (size_t begin = 0;;) {
    const size_t end = code.find('\n', begin);
    const std::string line = code.substr(
        begin, end == std::string::npos ? std::string::npos : end - begin);
    WrapGoFuncHeader(line, &lines);
    if (end == std::string::npos) break;
    begin = end + 1;
  }

  std::vector<std::string> out;
  out.reserve(lines.size() + lines.size() / 4);
  std::vector<GoBlock> stack;
  bool in_func = false;
  for (size_t i = 0; i < lines.size(); ++i) {
    const std::string& l = lines[i];
    const std::string s = GoStrip(l);
    if (!in_func) {
      out.push_back(l);
      if ((StartsWithText(l, "func ") || StartsWithText(l, ") ")) &&
          !l.empty() && l.back() == '{') {
        in_func = true;
        stack.assign(1, GoBlock(1, true));
      }
      continue;
    }
    if (l == "}") {
      in_func = false;
      out.push_back(l);
      continue;
    }
    const size_t d = GoIndent(l);
    if (!s.empty()) {
      while (stack.size() > 1 && d < stack.back().indent) stack.pop_back();
    }
    GoBlock& top = stack.back();
    const bool closer =
        (!s.empty() && (s[0] == '}' || s[0] == ')' || s[0] == ']')) ||
        StartsWithText(s, "case ") || StartsWithText(s, "default:");
    if (!s.empty() && !closer && d == top.indent && top.statements &&
        !StartsWithText(s, "//")) {
      const GoStmtKind kind = GoStatementKind(s);
      const size_t end = GoStatementEnd(lines, i);
      const bool multi = end > i;
      const bool prev_blank = !out.empty() && GoStrip(out.back()).empty();
      bool need = false;
      if (top.count > 0 && !prev_blank &&
          !StartsWithText(GoStrip(out.back()), "//")) {
        if (top.prev_multi) {
          // A multi-line statement stands apart, except that a defer may
          // follow the if that checked the error of what it releases, and
          // the check of an error stays with the assignment of it.
          const bool error_check =
              kind == kGoControl && top.prev_kind == kGoAssign &&
              StartsWithText(s, "if err") &&
              UsesGoName(BeforeBrace(s), GoAssignedNames(top.prev_text));
          need = !(kind == kGoDefer && top.prev_kind == kGoControl) &&
                 !error_check;
        } else if (kind == kGoDecl) {
          need = true;
        } else if (kind == kGoBranch) {
          need = top.lines >= 2;
        } else if (kind == kGoControl) {
          // An if, for or switch may only be cuddled with a single
          // assignment above it whose result it uses.
          const bool cuddled =
              (top.prev_kind == kGoAssign || top.prev_kind == kGoDecl) &&
              top.group == 1 &&
              UsesGoName(BeforeBrace(s), GoAssignedNames(top.prev_text));
          need = !cuddled;
        } else {
          need = top.prev_kind == kGoBranch;
          // An assignment that the next if, for or switch uses must be alone
          // with it, so it starts a new group.
          if (!need && kind == kGoAssign && !multi && end + 1 < lines.size()) {
            const std::string& next = lines[end + 1];
            if (GoIndent(next) == d && IsGoControl(GoStrip(next)) &&
                UsesGoName(BeforeBrace(next), GoAssignedNames(s))) {
              need = true;
            }
          }
        }
      }
      if (need || prev_blank) {
        if (need) out.push_back("");
        top.group = 0;
      }
      top.count++;
      top.group++;
      top.has_prev = true;
      top.prev_kind = kind;
      top.prev_text = s;
      top.prev_multi = multi;
    }
    if (!s.empty()) {
      for (GoBlock& block : stack) block.lines++;
    }
    out.push_back(l);
    if (EndsWithAnyOf(s, "{:([") && !StartsWithText(s, "//")) {
      const bool statements =
          s.back() == ':' || (s.back() == '{' && OpensGoStatementBlock(s));
      stack.push_back(GoBlock(d + 1, statements));
    }
  }

  std::string result;
  result.reserve(code.size() + out.size());
  for (size_t i = 0; i < out.size(); ++i) {
    if (i > 0) result += '\n';
    result += out[i];
  }
  return result;
}

class GoGenerator : public BaseGenerator {
 public:
  GoGenerator(const Parser& parser, const std::string& path,
              const std::string& file_name, const std::string& go_namespace)
      : BaseGenerator(parser, path, file_name, "" /* not used*/,
                      "" /* not used */, "go"),
        cur_name_space_(nullptr),
        namer_(WithFlagOptions(GoDefaultConfig(), parser.opts, path),
               GoKeywords()) {
    std::istringstream iss(go_namespace);
    std::string component;
    while (std::getline(iss, component, '.')) {
      go_namespace_.components.push_back(component);
    }
  }

  bool generate() {
    std::string one_file_code;

    if (!generateEnums(&one_file_code)) return false;
    if (!generateStructs(&one_file_code)) return false;
    if (!json_error_.empty()) {
      std::cerr << "error: " << json_error_ << "\n";
      return false;
    }
    if (!layout_error_.empty()) {
      std::cerr << "error: " << layout_error_ << "\n";
      return false;
    }
    if (!name_error_.empty()) {
      std::cerr << "error: " << name_error_ << "\n";
      return false;
    }

    if (parser_.opts.one_file) {
      std::string code = "";
      const bool is_enum = !parser_.enums_.vec.empty();
      BeginFile(LastNamespacePart(go_namespace_), true, is_enum, &code);
      code += one_file_code;
      const std::string filename =
          GeneratedFileName(path_, file_name_, parser_.opts);
      code = GoLintLayout(code);
      if (!parser_.opts.file_saver->SaveFile(filename.c_str(), code, false))
        return false;
    }

    if (parser_.opts.binary_schema_gen_embed) {
      if (!generate_bfbs_embed()) return false;
    }

    return true;
  }

  // Generates a Go source file containing the binary schema (.bfbs) as an
  // embedded byte slice, enabling runtime reflection without file I/O.
  //
  // Output file: {Type}BinarySchema.go
  // Contents:
  //   var {Type}BfbsData = []byte{0xAB, 0xCD, ...}
  //   func {Type}BinarySchemaBytes() []byte { return {Type}BfbsData }
  bool generate_bfbs_embed() {
    if (!parser_.root_struct_def_) return true;  // nothing to embed

    auto& struct_def = *parser_.root_struct_def_;
    const std::string type_name = namer_.Type(struct_def);

    Namespace& ns = go_namespace_.components.empty()
                        ? *struct_def.defined_namespace
                        : go_namespace_;

    std::string code;
    code += "// Code generated by the FlatBuffers compiler. DO NOT EDIT.\n\n";
    code += "package " +
            (ns.components.empty() ? struct_def.name
                                   : LastNamespacePart(ns)) +
            "\n\n";

    auto binary_schema_hex_text =
        BufferToHexText(parser_.builder_.GetBufferPointer(),
                        parser_.builder_.GetSize(), 80, "\t", "");

    code += "// " + type_name +
            "BfbsData contains the embedded binary schema (.bfbs)\n";
    code += "// for runtime reflection without external file I/O.\n";
    code += "var " + type_name + "BfbsData = []byte{\n";
    code += binary_schema_hex_text;
    code += "}\n\n";

    code += "// " + type_name +
            "BinarySchemaBytes returns the embedded binary schema.\n";
    code += "func " + type_name + "BinarySchemaBytes() []byte {\n";
    code += "\treturn " + type_name + "BfbsData\n";
    code += "}\n";

    std::string directory = namer_.Directories(ns);
    EnsureDirExists(directory);
    std::string filename = directory + type_name + "BinarySchema.go";
    return parser_.opts.file_saver->SaveFile(filename.c_str(),
                                             GoLintLayout(code), false);
  }

 private:
  bool generateEnums(std::string* one_file_code) {
    bool needs_imports = false;
    for (auto it = parser_.enums_.vec.begin(); it != parser_.enums_.vec.end();
         ++it) {
      if (!parser_.opts.one_file) {
        needs_imports = false;
        ResetImports();
      }
      auto& enum_def = **it;
      std::string enumcode;
      GenEnum(enum_def, &enumcode);
      if (enum_def.is_union && parser_.opts.generate_object_based_api) {
        GenNativeUnionCreator(enum_def, &enumcode);
        needs_imports = true;
      }
      if (parser_.opts.one_file) {
        *one_file_code += enumcode;
      } else {
        if (!SaveType(enum_def, enumcode, needs_imports, true)) return false;
      }
    }
    return true;
  }

  void GenNativeUnionCreator(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;

    GenNativeUnion(enum_def, code_ptr);
    GenNativeUnionPack(enum_def, code_ptr);
    GenNativeUnionUnPack(enum_def, code_ptr);
    GenUnionMatch(enum_def, code_ptr);
    if (parser_.opts.go_gen_json) GenNativeUnionJSON(enum_def, code_ptr);
  }

  bool generateStructs(std::string* one_file_code) {
    for (auto it = parser_.structs_.vec.begin();
         it != parser_.structs_.vec.end(); ++it) {
      if (!parser_.opts.one_file) {
        ResetImports();
      }
      std::string declcode;
      auto& struct_def = **it;
      GenStruct(struct_def, &declcode);
      if (parser_.opts.one_file) {
        *one_file_code += declcode;
      } else {
        if (!SaveType(struct_def, declcode, true, false)) return false;
      }
    }
    return true;
  }

  Namespace go_namespace_;
  Namespace* cur_name_space_;
  const IdlNamer namer_;

  struct NamespacePtrLess {
    bool operator()(const Definition* a, const Definition* b) const {
      return *a->defined_namespace < *b->defined_namespace;
    }
  };
  std::set<const Definition*, NamespacePtrLess> tracked_imported_namespaces_;
  bool needs_math_import_ = false;
  bool needs_bytes_import_ = false;
  bool needs_sort_import_ = false;
  bool needs_fmt_import_ = false;
  bool needs_slices_import_ = false;

  // Every receiver, parameter and local the generated Go declares ends in an
  // underscore: rcv_, t_, builder_, o_, x_, <field>Offset_ and so on. Generated
  // bodies name imported packages -- flatbuffers, math, and each referenced
  // namespace, imported under its own name -- and the schema's own types, any
  // of which may be a single word such as x, o or t. A plain local, or a
  // parameter named after a field, would shadow one and break the build. Only
  // a schema name that itself ends in an underscore can still collide.
  //
  // A name derived from a field also puts a role between the field and the
  // underscore: <field>Arg_ for a builder function's parameter (FieldArg),
  // <field>Offset_, <field>Length_ and so on for a local. No field can then
  // produce builder_, the parameter declared beside every <field>Arg_, as a
  // field named builder would if its parameter were just <field>_.

  // The parameter a builder function -- <Table>Add<Field>, Create<Struct> --
  // takes for a field. See the naming rule above.
  std::string FieldArg(const FieldDef& field) {
    return namer_.Variable(field) + "Arg_";
  }

  // `head` + `items` joined by ", " + `tail` as one line at `indent`, ending
  // in a newline, if it fits in the linter's 120 columns (a tab counts as one
  // column). Otherwise the items go one per line, one tab deeper, each with a
  // trailing comma, and `tail` starts the last line. `head` ends where the
  // list opens and `tail` starts where it closes: "f(" and ")", "T{" and "}".
  static std::string GoWrap(const std::string& indent, const std::string& head,
                            const std::vector<std::string>& items,
                            const std::string& tail) {
    std::string line = indent + head;
    for (size_t i = 0; i < items.size(); ++i) {
      if (i > 0) line += ", ";
      line += items[i];
    }
    line += tail;
    if (line.size() <= kGoMaxLineLength || items.empty()) return line + "\n";
    std::string wrapped = indent + head + "\n";
    for (const std::string& item : items) {
      wrapped += indent + "\t" + item + ",\n";
    }
    return wrapped + indent + tail + "\n";
  }

  // ── Fragments ──────────────────────────────────────────────────────
  //
  // A function whose length grows with a table's fields or a union's
  // variants is built as a sequence of fragments: each is one or more whole
  // Go statements at body indentation (one tab), ending in a newline, that
  // declares its own temporaries, so a run of fragments can be moved into a
  // method of its own (see ChunkFragments).
  typedef std::vector<std::string> GoFragments;

  static std::string JoinFragments(const GoFragments& frags) {
    std::string code;
    for (const std::string& frag : frags) code += frag;
    return code;
  }

  // What a run of fragments adds to a function, as the linters measure it:
  // decisions (if, for, case, && and ||: each is one for cyclop, and at most
  // two for gocognit at the nesting fragments have), lines (funlen counts
  // the blank lines GoLintLayout adds, so a blank line is counted after each
  // fragment) and statements (an upper bound for funlen: every line that
  // does not close a block).
  struct GoCost {
    int decisions = 0;
    int lines = 0;
    int stmts = 0;
    size_t depth = 0;  // the deepest indentation, in tabs

    GoCost& operator+=(const GoCost& other) {
      decisions += other.decisions;
      lines += other.lines;
      stmts += other.stmts;
      depth = (std::max)(depth, other.depth);
      return *this;
    }
  };

  // A function body holding at most this much stays inside every limit of
  // the linter configuration: cyclop 10 (one more than the decisions),
  // gocognit 30, funlen 60 lines and 40 statements, nestif 5. Lines and
  // statements keep a margin for the function's signature, its last
  // statement and the blank lines GoLintLayout adds inside a fragment.
  static GoCost GoChunkBudget() {
    GoCost budget;
    budget.decisions = 8;
    budget.lines = 40;
    budget.stmts = 30;
    return budget;
  }

  static bool GoCostFits(const GoCost& cost, const GoCost& budget) {
    return cost.decisions <= budget.decisions && cost.lines <= budget.lines &&
           cost.stmts <= budget.stmts;
  }

  static size_t CountText(const std::string& text, const std::string& what) {
    size_t count = 0;
    for (size_t pos = text.find(what); pos != std::string::npos;
         pos = text.find(what, pos + what.size())) {
      ++count;
    }
    return count;
  }

  // The cost of `code`, one or more fragments or a function's own
  // statements. Fragments have a few fixed shapes (a statement, or an if,
  // for or if-else holding statements, at most two blocks deep), so the
  // count is exact for decisions and lines and an upper bound for
  // statements; ChunkFragments reports a template that strays from them.
  static GoCost CostOf(const std::string& code) {
    GoCost cost;
    std::stringstream lines(code);
    std::string line;
    while (std::getline(lines, line)) {
      ++cost.lines;
      size_t indent = 0;
      while (indent < line.size() && line[indent] == '\t') ++indent;
      const std::string text = line.substr(indent);
      if (!text.empty()) cost.depth = (std::max)(cost.depth, indent);
      if (text.empty() || text[0] == '}' || text[0] == ')') continue;
      ++cost.stmts;
      if (StartsWithText(text, "if ") || StartsWithText(text, "for ") ||
          StartsWithText(text, "case ")) {
        ++cost.decisions;
      }
    }
    for (const char* op : {"} else if ", "&&", "||"}) {
      cost.decisions += static_cast<int>(CountText(code, op));
    }
    return cost;
  }

  static GoCost CostOf(const GoFragments& frags) {
    GoCost cost;
    for (const std::string& frag : frags) {
      cost += CostOf(frag);
      ++cost.lines;  // the blank line after the fragment
    }
    return cost;
  }

  // Splits `frags`, the statements of one function whose own other
  // statements cost `reserved`, into methods until what is left fits that
  // function: runs of fragments, in order, each within GoChunkBudget(),
  // become methods <prefix><N> of `owner` (or functions, if not
  // `is_method`), written to `methods` by
  // define(name, body), and are replaced by the fragment call(name, body). When
  // the calls are too many themselves they are split again, so the methods
  // form a tree. Fragments that already fit are returned unchanged, so a
  // small table keeps one function.
  GoFragments ChunkFragments(
      GoFragments frags, const GoCost& reserved, const Definition& owner,
      const std::string& prefix,
      const std::function<std::string(const std::string&, const std::string&)>&
          define,
      const std::function<std::string(const std::string&, const std::string&)>&
          call,
      std::string* methods, bool is_method = true) {
    const GoCost budget = GoChunkBudget();
    GoCost inline_budget = budget;
    inline_budget.decisions -= reserved.decisions;
    inline_budget.lines -= reserved.lines;
    inline_budget.stmts -= reserved.stmts;
    int next = 0;
    while (!GoCostFits(CostOf(frags), inline_budget)) {
      GoFragments calls;
      GoFragments group;
      const auto flush = [&]() {
        if (group.empty()) return;
        const std::string name = prefix + NumToString(next++);
        if (is_method) {
          ClaimMethod(owner, name);
        } else {
          ClaimName(owner, name);
        }
        const std::string body = JoinFragments(group);
        *methods += define(name, body);
        calls.push_back(call(name, body));
        group.clear();
      };
      for (const std::string& frag : frags) {
        // Every fragment fits a method of its own, at most three blocks
        // deep (nestif); a bigger one is a template that should have been
        // a method itself.
        const GoCost cost = CostOf(GoFragments{frag});
        if ((!GoCostFits(cost, budget) || cost.depth > 4) &&
            layout_error_.empty()) {
          layout_error_ = "internal error: a fragment of " + prefix +
                          " for " + owner.name +
                          " is larger than one Go function may be:\n" + frag;
        }
        GoFragments grown = group;
        grown.push_back(frag);
        if (!GoCostFits(CostOf(grown), budget)) flush();
        group.push_back(frag);
      }
      flush();
      // Each level at least halves the cost, as a call is never dearer
      // than the fragments it replaces; stop rather than loop if not.
      if (calls.size() >= frags.size()) {
        if (layout_error_.empty()) {
          layout_error_ = "internal error: " + prefix + " for " + owner.name +
                          " cannot be split into functions small enough";
        }
        return calls;
      }
      frags = calls;
    }
    return frags;
  }

  // `head` + `items` joined by ", " + `tail` at `indent`, ending in a
  // newline: one line if it fits in lll's 120 columns, otherwise as many
  // items on each line, one tab deeper, as fit, each with a trailing comma,
  // and `tail` on a line of its own. A long list then takes few lines,
  // which funlen counts.
  static std::string GoFill(const std::string& indent, const std::string& head,
                            const std::vector<std::string>& items,
                            const std::string& tail) {
    const std::string one = GoWrap(indent, head, items, tail);
    if (one.find('\n') == one.size() - 1) return one;
    std::string code = indent + head + "\n";
    std::string line;
    for (const std::string& item : items) {
      const std::string next =
          line.empty() ? indent + "\t" + item + "," : line + " " + item + ",";
      if (!line.empty() && next.size() > kGoMaxLineLength) {
        code += line + "\n";
        line = indent + "\t" + item + ",";
      } else {
        line = next;
      }
    }
    if (!line.empty()) code += line + "\n";
    return code + indent + tail + "\n";
  }

  // A sort.Slice call ordering `slice` by `less` (over i_ and j_), with the
  // function literal on its own lines if one line would be too long.
  static std::string GoSortSlice(const std::string& indent,
                                 const std::string& slice,
                                 const std::string& less) {
    const std::string line = indent + "sort.Slice(" + slice +
                             ", func(i_, j_ int) bool { return " + less + " })";
    if (line.size() <= kGoMaxLineLength) return line + "\n";
    return indent + "sort.Slice(" + slice + ", func(i_, j_ int) bool {\n" +
           indent + "\treturn " + less + "\n" + indent + "})\n";
  }

  // Most field accessors need to retrieve and test the field offset first,
  // this is the prefix code for that.
  std::string OffsetPrefix(const StructDef& struct_def, const FieldDef& field) {
    return "{\n\to_ := flatbuffers.UOffsetT(rcv_._tab.Offset(" +
           VtConst(struct_def, field) + "))\n\tif o_ != 0 {\n";
  }

  // ── Layout constants ────────────────────────────────────────────────
  //
  // The numbers that describe a table's layout -- each field's vtable
  // offset and builder slot, the number of fields, and the scalar defaults
  // other than 0 and 1 -- are named by unexported, file-local constants
  // (vt<Type><Field>, slot<Type><Field>, numFields<Type>, def<Type><Field>),
  // declared after the table's type, so the code that uses them carries no
  // magic numbers. The values, and so the wire format, are unchanged.

  std::string VtConst(const StructDef& struct_def, const FieldDef& field) {
    return "vt" + namer_.Type(struct_def) + namer_.Field(field);
  }

  std::string SlotConst(const StructDef& struct_def, const FieldDef& field) {
    return "slot" + namer_.Type(struct_def) + namer_.Field(field);
  }

  std::string NumFieldsConst(const StructDef& struct_def) {
    return "numFields" + namer_.Type(struct_def);
  }

  // A table field's default gets a constant when it is a number other than
  // 0 and 1, the two numbers the linter accepts as they are.
  static bool HasDefaultConst(const FieldDef& field) {
    if (field.IsScalarOptional()) return false;
    const BaseType base = field.value.type.base_type;
    if (!IsInteger(base) && !IsFloat(base)) return false;
    const std::string& constant = field.value.constant;
    if (IsFloat(base) && (StringIsFlatbufferNan(constant) ||
                          StringIsFlatbufferPositiveInfinity(constant) ||
                          StringIsFlatbufferNegativeInfinity(constant))) {
      return false;
    }
    double value = 0;
    if (!StringToNumber(constant.c_str(), &value)) return true;
    return value != 0 && value != 1;
  }

  std::string DefaultConst(const StructDef& struct_def, const FieldDef& field) {
    return "def" + namer_.Type(struct_def) + namer_.Field(field);
  }

  // The Go expression for a table field's default value.
  std::string DefaultValue(const StructDef& struct_def, const FieldDef& field) {
    return HasDefaultConst(field) ? DefaultConst(struct_def, field)
                                  : GenConstant(field);
  }

  // Records `name`, a package-level identifier generated for `def`, and fails
  // generation if another definition of the same Go package already
  // generated it: two names built by concatenation can meet (vtABC from
  // table AB's field c and from table A's field b_c), and the Go would not
  // compile.
  void ClaimName(const Definition& def, const std::string& name) {
    const Namespace& ns = go_namespace_.components.empty()
                              ? *def.defined_namespace
                              : go_namespace_;
    const std::string package = namer_.Directories(ns);
    auto inserted =
        claimed_names_[package].insert(std::make_pair(name, def.name));
    if (!inserted.second && inserted.first->second != def.name &&
        name_error_.empty()) {
      name_error_ = "the Go identifier " + name + " generated for " + def.name +
                    " is also generated for " + inserted.first->second +
                    " in the same package; rename a type or field";
    } else if (!inserted.second && name_error_.empty()) {
      name_error_ = "the Go identifier " + name + " is generated twice for " +
                    def.name + "; rename a field";
    }
  }

  // Records `method`, an unexported method generated for type `def`, so that
  // two fields whose names concatenate alike fail generation instead of
  // emitting a method twice.
  void ClaimMethod(const Definition& def, const std::string& method) {
    ClaimName(def, def.name + "." + method);
  }

  // The constant block naming a table's layout. See "Layout constants".
  void GenTableLayoutConsts(const StructDef& struct_def,
                            std::string* code_ptr) {
    std::string& code = *code_ptr;
    std::string consts;
    const auto add = [&](const std::string& name, const std::string& value) {
      ClaimName(struct_def, name);
      consts += "\t" + name + " = " + value + "\n";
    };
    add(NumFieldsConst(struct_def), NumToString(struct_def.fields.vec.size()));
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.deprecated) continue;
      add(VtConst(struct_def, field), NumToString(field.value.offset));
      add(SlotConst(struct_def, field),
          NumToString(it - struct_def.fields.vec.begin()));
      if (HasDefaultConst(field)) {
        add(DefaultConst(struct_def, field), GenConstant(field));
      }
    }
    std::string sizes;
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.deprecated) continue;
      const Type& type = field.value.type;
      if (IsStruct(type)) {
        add(StructSizeConst(struct_def, field),
            NumToString(type.struct_def->bytesize));
      } else if (IsVector(type) && !HasRuntimeElementSize(type.VectorType())) {
        add(ElemSizeConst(struct_def, field),
            NumToString(InlineSize(type.VectorType())));
        add(ElemAlignConst(struct_def, field),
            NumToString(InlineAlignment(type.VectorType())));
      } else if (type.base_type == BASE_TYPE_UNION) {
        for (const EnumVal* ev : type.enum_def->Vals()) {
          if (ev->union_type.struct_def == nullptr ||
              !ev->union_type.struct_def->fixed) {
            continue;
          }
          add(VariantSizeConst(struct_def, field, *ev),
              NumToString(ev->union_type.struct_def->bytesize));
        }
      }
    }
    code += "// The layout of " + namer_.Type(struct_def) +
            ": its number of fields, each field's vtable offset (vt*) and\n";
    code +=
        "// builder slot (slot*), the scalar defaults (def*), and the sizes\n";
    code +=
        "// of structs and of vector elements the runtime has no size for.\n";
    code += "const (\n" + consts + ")\n\n";
  }

  // The byte size of an inline struct field of a table, for its verifier.
  std::string StructSizeConst(const StructDef& struct_def,
                              const FieldDef& field) {
    return "structSize" + namer_.Type(struct_def) + namer_.Field(field);
  }

  // The byte size of a fixed struct variant of a union field.
  std::string VariantSizeConst(const StructDef& struct_def,
                               const FieldDef& field, const EnumVal& ev) {
    return "variantSize" + namer_.Type(struct_def) + namer_.Field(field) +
           namer_.Variant(ev);
  }

  std::string ElemSizeConst(const StructDef& struct_def,
                            const FieldDef& field) {
    return "elemSize" + namer_.Type(struct_def) + namer_.Field(field);
  }

  std::string ElemAlignConst(const StructDef& struct_def,
                             const FieldDef& field) {
    return "elemAlign" + namer_.Type(struct_def) + namer_.Field(field);
  }

  // The runtime constant (flatbuffers.Size*) giving both the size and the
  // alignment of a vector element of `type`, or "" if there is none: a struct
  // element, or one whose inline size differs from the runtime's.
  std::string RuntimeElementSize(const Type& type) {
    std::string name;
    size_t size = 0;
    if (IsScalar(type.base_type)) {
      name = "flatbuffers.Size" + namer_.Method(GenTypeBasic(type));
      size = SizeOf(type.base_type);
    } else if (type.base_type == BASE_TYPE_STRUCT && type.struct_def->fixed) {
      return "";
    } else {
      name = "flatbuffers.SizeUOffsetT";
      size = sizeof(uoffset_t);
    }
    if (InlineSize(type) != size || InlineAlignment(type) != size) return "";
    return name;
  }

  bool HasRuntimeElementSize(const Type& type) {
    return !RuntimeElementSize(type).empty();
  }

  // The size of an element of vector field `field`, and its alignment.
  std::string ElemSizeExpr(const StructDef& struct_def, const FieldDef& field) {
    const std::string runtime =
        RuntimeElementSize(field.value.type.VectorType());
    return runtime.empty() ? ElemSizeConst(struct_def, field) : runtime;
  }

  std::string ElemAlignExpr(const StructDef& struct_def,
                            const FieldDef& field) {
    const std::string runtime =
        RuntimeElementSize(field.value.type.VectorType());
    return runtime.empty() ? ElemAlignConst(struct_def, field) : runtime;
  }

  // ── Struct layout constants: size<Type>, align<Type>, the offset of each
  // field (off<Type><Field>), and the padding the builder writes after a
  // field (pad<Type><Field>); a nested struct's own size, alignment and
  // paddings are named by its path (size<Type><Field>, pad<Type><Field><Sub>).

  void GenStructLayoutConsts(const StructDef& struct_def,
                             std::string* code_ptr) {
    std::string consts;
    const auto add = [&](const std::string& name, size_t value) {
      ClaimName(struct_def, name);
      consts += "\t" + name + " = " + NumToString(value) + "\n";
    };
    const std::string type = namer_.Type(struct_def);
    add("size" + type, struct_def.bytesize);
    add("align" + type, struct_def.minalign);
    for (const FieldDef* field : struct_def.fields.vec) {
      add("off" + type + namer_.Field(*field), field->value.offset);
    }
    GenStructBuilderConsts(struct_def, type, true, add);
    std::string& code = *code_ptr;
    code += "// The layout of " + type +
            ": its size and alignment, the offset of each field (off*),\n";
    code +=
        "// and the padding written after a field (pad*), nested structs by "
        "path.\n";
    code += "const (\n" + consts + ")\n\n";
  }

  // The paddings of struct_def's fields, and the size and alignment of each
  // nested struct, named by `path`, as StructBuilderBody uses them.
  template <typename Add>
  void GenStructBuilderConsts(const StructDef& struct_def,
                              const std::string& path, bool top,
                              const Add& add) {
    if (!top) {
      add("size" + path, struct_def.bytesize);
      add("align" + path, struct_def.minalign);
    }
    for (const FieldDef* field : struct_def.fields.vec) {
      const std::string field_path = path + namer_.Field(*field);
      if (field->padding) add("pad" + field_path, field->padding);
      if (IsStruct(field->value.type)) {
        GenStructBuilderConsts(*field->value.type.struct_def, field_path, false,
                               add);
      }
    }
  }

  // Begin a class declaration.
  void BeginClass(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;

    code += "type " + namer_.Type(struct_def) + " struct {\n\t";

    // _ is reserved in flatbuffers field names, so no chance of name
    // conflict:
    code += "_tab ";
    code += struct_def.fixed ? "flatbuffers.Struct" : "flatbuffers.Table";
    code += "\n}\n\n";
    if (struct_def.fixed) {
      GenStructLayoutConsts(struct_def, code_ptr);
    } else {
      GenTableLayoutConsts(struct_def, code_ptr);
    }
  }

  // Construct the name of the type for this enum.
  std::string GetEnumTypeName(const EnumDef& enum_def) {
    return WrapInNameSpaceAndTrack(&enum_def, namer_.Type(enum_def));
  }

  // Create a type for the enum values.
  void GenEnumType(const EnumDef& enum_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "type " + GetEnumTypeName(enum_def) + " ";
    code += GenTypeBasic(enum_def.underlying_type) + "\n\n";
  }

  // Begin enum code with a class declaration.
  void BeginEnum(std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "const (\n";
  }

  // A single enum member.
  void EnumMember(const EnumDef& enum_def, const EnumVal& ev,
                  size_t max_name_length, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "\t";
    code += namer_.EnumVariant(enum_def, ev);
    code += " ";
    code += std::string(max_name_length - ev.name.length(), ' ');
    code += GetEnumTypeName(enum_def);
    code += " = ";
    code += enum_def.ToString(ev) + "\n";
  }

  // End enum code.
  void EndEnum(std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += ")\n\n";
  }

  // The unexported constant holding a variant's name (see GenEnum).
  std::string EnumNameConst(const EnumDef& enum_def, const EnumVal& ev) {
    // Numbered by the variant's position rather than named after it: a map
    // entry holds a variant's exported name and this constant side by side,
    // and with long variant names two copies of the name do not fit on a
    // line.
    const auto& vals = enum_def.Vals();
    const size_t index = static_cast<size_t>(
        std::find(vals.begin(), vals.end(), &ev) - vals.begin());
    return "name" + namer_.Type(enum_def) + NumToString(index);
  }

  // Begin enum name map.
  void BeginEnumNames(const EnumDef& enum_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "var EnumNames";
    code += enum_def.name;
    code += " = map[" + GetEnumTypeName(enum_def) + "]string{\n";
  }

  // A single enum name member.
  void EnumNameMember(const EnumDef& enum_def, const EnumVal& ev,
                      std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "\t" + namer_.EnumVariant(enum_def, ev) + ": " +
            EnumNameConst(enum_def, ev) + ",\n";
  }

  // End enum name map.
  void EndEnumNames(std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "}\n\n";
  }

  // Generate String() method on enum type.
  void EnumStringer(const EnumDef& enum_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string enum_type = namer_.Type(enum_def);
    code += "func (v_ " + enum_type + ") String() string {\n";
    code += "\tif s_, ok_ := EnumNames" + enum_type + "[v_]; ok_ {\n";
    code += "\t\treturn s_\n";
    code += "\t}\n";
    code += "\treturn \"" + enum_def.name;
    code += "(\" + strconv.FormatInt(int64(v_), 10) + \")\"\n";
    code += "}\n\n";
  }

  // Begin enum value map.
  void BeginEnumValues(const EnumDef& enum_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "var EnumValues";
    code += namer_.Type(enum_def);
    code += " = map[string]" + GetEnumTypeName(enum_def) + "{\n";
  }

  // A single enum value member.
  void EnumValueMember(const EnumDef& enum_def, const EnumVal& ev,
                       std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "\t" + EnumNameConst(enum_def, ev) + ": " +
            namer_.EnumVariant(enum_def, ev) + ",\n";
  }

  // End enum value map.
  void EndEnumValues(std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "}\n\n";
  }

  // Initialize a new struct or table from existing data.
  void NewRootTypeFromBuffer(const StructDef& struct_def,
                             std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string size_prefix[] = {"", "SizePrefixed"};
    const std::string struct_type = namer_.Type(struct_def);

    bool has_file_identifier = (parser_.root_struct_def_ == &struct_def) &&
                               parser_.file_identifier_.length();

    if (has_file_identifier) {
      code += "const " + struct_type + "Identifier = \"" +
              parser_.file_identifier_ + "\"\n\n";
    }

    for (int i = 0; i < 2; i++) {
      code += "func Get" + size_prefix[i] + "RootAs" + struct_type;
      code += "(buf_ []byte, offset_ flatbuffers.UOffsetT) ";
      code += "*" + struct_type + "";
      code += " {\n";
      if (i == 0) {
        code += "\tn_ := flatbuffers.GetUOffsetT(buf_[offset_:])\n";
      } else {
        code +=
            "\tn_ := "
            "flatbuffers.GetUOffsetT(buf_[offset_+flatbuffers.SizeUint32:])\n";
      }
      code += "\tx_ := &" + struct_type + "{}\n";
      if (i == 0) {
        code += "\tx_.Init(buf_, n_+offset_)\n";
      } else {
        code += "\tx_.Init(buf_, n_+offset_+flatbuffers.SizeUint32)\n";
      }
      code += "\treturn x_\n";
      code += "}\n\n";

      code += "func Finish" + size_prefix[i] + struct_type +
              "Buffer(builder_ *flatbuffers.Builder, offset_ "
              "flatbuffers.UOffsetT) {\n";
      if (has_file_identifier) {
        code += "\tidentifierBytes_ := []byte(" + struct_type + "Identifier)\n";
        code += "\tbuilder_.Finish" + size_prefix[i] +
                "WithFileIdentifier(offset_, identifierBytes_)\n";
      } else {
        code += "\tbuilder_.Finish" + size_prefix[i] + "(offset_)\n";
      }
      code += "}\n\n";

      if (has_file_identifier) {
        code += "func " + size_prefix[i] + struct_type +
                "BufferHasIdentifier(buf_ []byte) bool {\n";
        code += "\treturn flatbuffers." + size_prefix[i] +
                "BufferHasIdentifier(buf_, " + struct_type + "Identifier)\n";
        code += "}\n\n";
      }
    }
  }

  // Initialize an existing object with other data, to avoid an allocation.
  void InitializeExisting(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;

    GenReceiver(struct_def, code_ptr);
    code += " Init(buf_ []byte, i_ flatbuffers.UOffsetT) ";
    code += "{\n";
    code += "\trcv_._tab.Bytes = buf_\n";
    code += "\trcv_._tab.Pos = i_\n";
    code += "}\n\n";
  }

  // Implement the table accessor
  void GenTableAccessor(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;

    GenReceiver(struct_def, code_ptr);
    code += " Table() flatbuffers.Table ";
    code += "{\n";

    if (struct_def.fixed) {
      code += "\treturn rcv_._tab.Table\n";
    } else {
      code += "\treturn rcv_._tab\n";
    }
    code += "}\n\n";
  }

  // Get the length of a vector.
  void GetVectorLen(const StructDef& struct_def, const FieldDef& field,
                    std::string* code_ptr) {
    std::string& code = *code_ptr;

    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field) + "Length(";
    code += ") int " + OffsetPrefix(struct_def, field);
    code += "\t\treturn rcv_._tab.VectorLen(o_)\n\t}\n";
    code += "\treturn 0\n}\n\n";
  }

  // Get a [ubyte] vector as a byte slice.
  void GetUByteSlice(const StructDef& struct_def, const FieldDef& field,
                     std::string* code_ptr) {
    std::string& code = *code_ptr;

    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field) + "Bytes(";
    code += ") []byte " + OffsetPrefix(struct_def, field);
    code += "\t\treturn rcv_._tab.ByteVector(o_ + rcv_._tab.Pos)\n\t}\n";
    code += "\treturn nil\n}\n\n";
  }

  // The constant naming the offset of a struct's field.
  std::string OffConst(const StructDef& struct_def, const FieldDef& field) {
    return "off" + namer_.Type(struct_def) + namer_.Field(field);
  }

  // Get the value of a struct's scalar.
  void GetScalarFieldOfStruct(const StructDef& struct_def,
                              const FieldDef& field, std::string* code_ptr) {
    std::string& code = *code_ptr;
    std::string getter = GenGetter(field.value.type);
    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "() " + TypeName(field) + " {\n";
    code += "\treturn " +
            CastToEnum(field.value.type, getter + "(rcv_._tab.Pos + " +
                                             OffConst(struct_def, field) + ")");
    code += "\n}\n";
  }

  // Get the value of a table's scalar.
  void GetScalarFieldOfTable(const StructDef& struct_def, const FieldDef& field,
                             std::string* code_ptr) {
    std::string& code = *code_ptr;
    std::string getter = GenGetter(field.value.type);
    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "() " + TypeName(field) + " ";
    code += OffsetPrefix(struct_def, field);
    if (field.IsScalarOptional()) {
      code += "\t\tv_ := ";
    } else {
      code += "\t\treturn ";
    }
    code += CastToEnum(field.value.type, getter + "(o_ + rcv_._tab.Pos)");
    if (field.IsScalarOptional()) {
      code += "\n\t\treturn &v_";
    }
    code += "\n\t}\n";
    code += "\treturn " + DefaultValue(struct_def, field) + "\n";
    code += "}\n\n";
  }

  // Get a struct by initializing an existing struct.
  // Specific to Struct.
  void GetStructFieldOfStruct(const StructDef& struct_def,
                              const FieldDef& field, std::string* code_ptr) {
    std::string& code = *code_ptr;
    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "(obj_ *" + TypeName(field);
    code += ") *" + TypeName(field);
    code += " {\n";
    code += "\tif obj_ == nil {\n";
    code += "\t\tobj_ = new(" + TypeName(field) + ")\n";
    code += "\t}\n";
    code += "\tobj_.Init(rcv_._tab.Bytes, rcv_._tab.Pos+";
    code += OffConst(struct_def, field) + ")";
    code += "\n\treturn obj_\n";
    code += "}\n";
  }

  // Get a struct by initializing an existing struct.
  // Specific to Table.
  void GetStructFieldOfTable(const StructDef& struct_def, const FieldDef& field,
                             std::string* code_ptr) {
    std::string& code = *code_ptr;
    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "(obj_ *";
    code += TypeName(field);
    code += ") *" + TypeName(field) + " " + OffsetPrefix(struct_def, field);
    if (field.value.type.struct_def->fixed) {
      code += "\t\tx_ := o_ + rcv_._tab.Pos\n";
    } else {
      code += "\t\tx_ := rcv_._tab.Indirect(o_ + rcv_._tab.Pos)\n";
    }
    code += "\t\tif obj_ == nil {\n";
    code += "\t\t\tobj_ = new(" + TypeName(field) + ")\n";
    code += "\t\t}\n";
    code += "\t\tobj_.Init(rcv_._tab.Bytes, x_)\n";
    code += "\t\treturn obj_\n\t}\n\treturn nil\n";
    code += "}\n\n";
  }

  // Get the value of a string.
  void GetStringField(const StructDef& struct_def, const FieldDef& field,
                      std::string* code_ptr) {
    std::string& code = *code_ptr;
    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "() " + TypeName(field) + " ";
    code += OffsetPrefix(struct_def, field) + "\t\treturn " +
            GenGetter(field.value.type);
    code += "(o_ + rcv_._tab.Pos)\n\t}\n\treturn nil\n";
    code += "}\n\n";
  }

  // Get the value of a union from an object.
  void GetUnionField(const StructDef& struct_def, const FieldDef& field,
                     std::string* code_ptr) {
    std::string& code = *code_ptr;
    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field) + "(";
    code += "obj_ " + GenTypePointer(field.value.type) + ") bool ";
    code += OffsetPrefix(struct_def, field);
    code += "\t\t" + GenGetter(field.value.type);
    code += "(obj_, o_)\n\t\treturn true\n\t}\n";
    code += "\treturn false\n";
    code += "}\n\n";
  }

  // Get the value of a vector's struct member.
  void GetMemberOfVectorOfStruct(const StructDef& struct_def,
                                 const FieldDef& field, std::string* code_ptr) {
    std::string& code = *code_ptr;
    auto vectortype = field.value.type.VectorType();

    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "(obj_ *" + TypeName(field);
    code += ", j_ int) bool " + OffsetPrefix(struct_def, field);
    code += "\t\tx_ := rcv_._tab.Vector(o_)\n";
    code += "\t\tx_ += flatbuffers.UOffsetT(j_) * ";
    code += ElemSizeExpr(struct_def, field) + "\n";
    if (!(vectortype.struct_def->fixed)) {
      code += "\t\tx_ = rcv_._tab.Indirect(x_)\n";
    }
    code += "\t\tobj_.Init(rcv_._tab.Bytes, x_)\n";
    code += "\t\treturn true\n\t}\n";
    code += "\treturn false\n";
    code += "}\n\n";
  }

  void GetMemberOfVectorOfStructByKey(const StructDef& struct_def,
                                      const FieldDef& field,
                                      std::string* code_ptr) {
    std::string& code = *code_ptr;
    auto vectortype = field.value.type.VectorType();
    FLATBUFFERS_ASSERT(vectortype.struct_def->has_key);

    auto& vector_struct_fields = vectortype.struct_def->fields.vec;
    auto kit =
        std::find_if(vector_struct_fields.begin(), vector_struct_fields.end(),
                     [&](FieldDef* vector_struct_field) {
                       return vector_struct_field->key;
                     });

    auto& key_field = **kit;
    FLATBUFFERS_ASSERT(key_field.key);

    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Field(field) + "ByKey";
    code += "(obj_ *" + TypeName(field);
    code += ", key_ " + NativeType(key_field.value.type) + ") bool " +
            OffsetPrefix(struct_def, field);
    code += "\t\tx_ := rcv_._tab.Vector(o_)\n";
    code += "\t\treturn ";
    code += "obj_.LookupByKey(key_, x_, rcv_._tab.Bytes)\n";
    code += "\t}\n";
    code += "\treturn false\n";
    code += "}\n\n";
  }

  // Get the value of a vector's non-struct member.
  void GetMemberOfVectorOfNonStruct(const StructDef& struct_def,
                                    const FieldDef& field,
                                    std::string* code_ptr) {
    std::string& code = *code_ptr;
    auto vectortype = field.value.type.VectorType();

    GenReceiver(struct_def, code_ptr);
    code += " " + namer_.Function(field);
    code += "(j_ int) " + TypeName(field) + " ";
    code += OffsetPrefix(struct_def, field);
    code += "\t\ta_ := rcv_._tab.Vector(o_)\n";
    code +=
        "\t\treturn " + CastToEnum(field.value.type,
                                   GenGetter(field.value.type) +
                                       "(a_ + flatbuffers.UOffsetT(j_*" +
                                       ElemSizeExpr(struct_def, field) + "))");
    code += "\n\t}\n";
    if (IsString(vectortype)) {
      code += "\treturn nil\n";
    } else if (vectortype.base_type == BASE_TYPE_BOOL) {
      code += "\treturn false\n";
    } else {
      code += "\treturn 0\n";
    }
    code += "}\n\n";
  }

  // Begin the creator function signature.
  void BeginBuilderArgs(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;

    if (code.substr(code.length() - 2) != "\n\n") {
      // a previous mutate has not put an extra new line
      code += "\n";
    }
    code += "func Create" + struct_def.name;
    code += "(builder_ *flatbuffers.Builder";
  }

  // Recursively generate arguments for a constructor, to deal with nested
  // structs.
  void StructBuilderArgs(const StructDef& struct_def, const char* nameprefix,
                         std::string* code_ptr) {
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      auto& field = **it;
      if (IsStruct(field.value.type)) {
        // Generate arguments for a struct inside a struct. To ensure names
        // don't clash, and to make it obvious these arguments are constructing
        // a nested struct, prefix the name with the field name.
        StructBuilderArgs(*field.value.type.struct_def,
                          (nameprefix + (field.name + "_")).c_str(), code_ptr);
      } else {
        std::string& code = *code_ptr;
        code += std::string(", ") + nameprefix;
        code += FieldArg(field);
        code += " " + TypeName(field);
      }
    }
  }

  // End the creator function signature.
  void EndBuilderArgs(std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += ") flatbuffers.UOffsetT {\n";
  }

  // Recursively generate struct construction statements and instert manual
  // padding.
  // `path` names the struct's layout constants: the outer struct's type,
  // then the field names down to this nested struct (GenStructLayoutConsts).
  void StructBuilderBody(const StructDef& struct_def, const char* nameprefix,
                         const std::string& path, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "\tbuilder_.Prep(align" + path + ", size" + path + ")\n";
    for (auto it = struct_def.fields.vec.rbegin();
         it != struct_def.fields.vec.rend(); ++it) {
      auto& field = **it;
      const std::string field_path = path + namer_.Field(field);
      if (field.padding) code += "\tbuilder_.Pad(pad" + field_path + ")\n";
      if (IsStruct(field.value.type)) {
        StructBuilderBody(*field.value.type.struct_def,
                          (nameprefix + (field.name + "_")).c_str(), field_path,
                          code_ptr);
      } else {
        code += "\tbuilder_.Prepend" + GenMethod(field) + "(";
        code += CastToBaseType(field.value.type, nameprefix + FieldArg(field)) +
                ")\n";
      }
    }
  }

  void EndBuilderBody(std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "\treturn builder_.Offset()\n";
    code += "}\n";
  }

  // Get the value of a table's starting offset.
  void GetStartOfTable(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "func " + namer_.Type(struct_def) + "Start";
    code += "(builder_ *flatbuffers.Builder) {\n";
    code += "\tbuilder_.StartObject(" + NumFieldsConst(struct_def) + ")\n}\n";
  }

  // Set the value of a table's field.
  void BuildFieldOfTable(const StructDef& struct_def, const FieldDef& field,
                         std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string field_var = FieldArg(field);
    code += "func " + namer_.Type(struct_def) + "Add" + namer_.Function(field);
    code += "(builder_ *flatbuffers.Builder, ";
    code += field_var + " ";
    if (!IsScalar(field.value.type.base_type) && (!struct_def.fixed)) {
      code += "flatbuffers.UOffsetT";
    } else {
      code += GenTypeGet(field.value.type);
    }
    code += ") {\n";
    const std::string value =
        !IsScalar(field.value.type.base_type) && !struct_def.fixed
            ? field_var
            : CastToBaseType(field.value.type, field_var);
    if (field.IsScalarOptional()) {
      code += "\tbuilder_.Prepend" + GenMethod(field) + "(" + value + ")\n";
      code += "\tbuilder_.Slot(" + SlotConst(struct_def, field) + ")\n";
    } else {
      code += GoWrap("\t", "builder_.Prepend" + GenMethod(field) + "Slot(",
                     {SlotConst(struct_def, field), value,
                      DefaultValue(struct_def, field)},
                     ")");
    }
    code += "}\n";
  }

  // Set the value of one of the members of a table's vector.
  void BuildVectorOfTable(const StructDef& struct_def, const FieldDef& field,
                          std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "func " + namer_.Type(struct_def) + "Start";
    code += namer_.Function(field);
    code += "Vector(builder_ *flatbuffers.Builder, numElems_ int) ";
    code += "flatbuffers.UOffsetT {\n\treturn builder_.StartVector(";
    code += ElemSizeExpr(struct_def, field);
    code += ", numElems_, " + ElemAlignExpr(struct_def, field);
    code += ")\n}\n";
  }

  // Get the offset of the end of a table.
  void GetEndOffsetOnTable(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "func " + namer_.Type(struct_def) + "End";
    code += "(builder_ *flatbuffers.Builder) flatbuffers.UOffsetT ";
    code += "{\n\treturn builder_.EndObject()\n}\n";
  }

  // Generate the receiver for function signatures.
  void GenReceiver(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code += "func (rcv_ *" + namer_.Type(struct_def) + ")";
  }

  // Generate a struct field getter, conditioned on its child type(s).
  void GenStructAccessor(const StructDef& struct_def, const FieldDef& field,
                         std::string* code_ptr) {
    GenComment(field.doc_comment, code_ptr, nullptr, "");
    if (IsScalar(field.value.type.base_type)) {
      if (struct_def.fixed) {
        GetScalarFieldOfStruct(struct_def, field, code_ptr);
      } else {
        GetScalarFieldOfTable(struct_def, field, code_ptr);
      }
    } else {
      switch (field.value.type.base_type) {
        case BASE_TYPE_STRUCT:
          if (struct_def.fixed) {
            GetStructFieldOfStruct(struct_def, field, code_ptr);
          } else {
            GetStructFieldOfTable(struct_def, field, code_ptr);
          }
          break;
        case BASE_TYPE_STRING:
          GetStringField(struct_def, field, code_ptr);
          break;
        case BASE_TYPE_VECTOR: {
          auto vectortype = field.value.type.VectorType();
          if (vectortype.base_type == BASE_TYPE_STRUCT) {
            GetMemberOfVectorOfStruct(struct_def, field, code_ptr);
            // TODO(michaeltle): Support querying fixed struct by key.
            // Currently, we only support keyed tables.
            if (!vectortype.struct_def->fixed &&
                vectortype.struct_def->has_key) {
              GetMemberOfVectorOfStructByKey(struct_def, field, code_ptr);
            }
          } else {
            GetMemberOfVectorOfNonStruct(struct_def, field, code_ptr);
          }
          break;
        }
        case BASE_TYPE_UNION:
          GetUnionField(struct_def, field, code_ptr);
          break;
        default:
          FLATBUFFERS_ASSERT(0);
      }
    }
    if (IsVector(field.value.type)) {
      GetVectorLen(struct_def, field, code_ptr);
      if (field.value.type.element == BASE_TYPE_UCHAR) {
        GetUByteSlice(struct_def, field, code_ptr);
      }
    }
  }

  // Mutate the value of a struct's scalar.
  void MutateScalarFieldOfStruct(const StructDef& struct_def,
                                 const FieldDef& field, std::string* code_ptr) {
    std::string& code = *code_ptr;
    std::string setter =
        "rcv_._tab.Mutate" + namer_.Method(GenTypeBasic(field.value.type));
    GenReceiver(struct_def, code_ptr);
    code += " Mutate" + namer_.Function(field);
    code +=
        "(n_ " + GenTypeGet(field.value.type) + ") bool {\n\treturn " + setter;
    code += "(rcv_._tab.Pos+" + OffConst(struct_def, field) + ", ";
    code += CastToBaseType(field.value.type, "n_") + ")\n}\n\n";
  }

  // Mutate the value of a table's scalar.
  void MutateScalarFieldOfTable(const StructDef& struct_def,
                                const FieldDef& field, std::string* code_ptr) {
    std::string& code = *code_ptr;
    std::string setter = "rcv_._tab.Mutate" +
                         namer_.Method(GenTypeBasic(field.value.type)) + "Slot";
    GenReceiver(struct_def, code_ptr);
    code += " Mutate" + namer_.Function(field);
    code += "(n_ " + GenTypeGet(field.value.type) + ") bool {\n\treturn ";
    code += setter + "(" + VtConst(struct_def, field) + ", ";
    code += CastToBaseType(field.value.type, "n_") + ")\n";
    code += "}\n\n";
  }

  // Mutate an element of a vector of scalars.
  void MutateElementOfVectorOfNonStruct(const StructDef& struct_def,
                                        const FieldDef& field,
                                        std::string* code_ptr) {
    std::string& code = *code_ptr;
    auto vectortype = field.value.type.VectorType();
    std::string setter =
        "rcv_._tab.Mutate" + namer_.Method(GenTypeBasic(vectortype));
    GenReceiver(struct_def, code_ptr);
    code += " Mutate" + namer_.Function(field);
    code += "(j_ int, n_ " + TypeName(field) + ") bool ";
    code += OffsetPrefix(struct_def, field);
    code += "\t\ta_ := rcv_._tab.Vector(o_)\n";
    code += "\t\treturn " + setter + "(";
    code += "a_+flatbuffers.UOffsetT(j_*";
    code += ElemSizeExpr(struct_def, field) + "), ";
    code += CastToBaseType(vectortype, "n_") + ")\n";
    code += "\t}\n";
    code += "\treturn false\n";
    code += "}\n\n";
  }

  // Generate a struct field setter, conditioned on its child type(s).
  void GenStructMutator(const StructDef& struct_def, const FieldDef& field,
                        std::string* code_ptr) {
    GenComment(field.doc_comment, code_ptr, nullptr, "");
    if (IsScalar(field.value.type.base_type)) {
      if (struct_def.fixed) {
        MutateScalarFieldOfStruct(struct_def, field, code_ptr);
      } else {
        MutateScalarFieldOfTable(struct_def, field, code_ptr);
      }
    } else if (IsVector(field.value.type)) {
      if (IsScalar(field.value.type.element)) {
        MutateElementOfVectorOfNonStruct(struct_def, field, code_ptr);
      }
    }
  }

  // A statement returning err_ wrapped with `context` (wrapcheck): the text
  // gains "<context>: ", and errors.Is and errors.As still see err_.
  std::string GoWrapErr(const std::string& context,
                        const std::string& err = "err_",
                        const std::string& results = "") {
    needs_fmt_import_ = true;
    return "return " + results + "fmt.Errorf(\"" + context + ": %w\", " + err +
           ")";
  }

  // Generate the root verifier entry point and per-table verifier function.
  // Only called for non-fixed (table) types.
  void GenVerifier(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string struct_type = namer_.Type(struct_def);
    // Errors are wrapped with "verify <Table>: <step>" or
    // "verify <Table>.<field>[: <check>]", in the schema's names.
    const std::string context = "verify " + struct_def.name;
    // The methods the verifier calls, written after it.
    std::string methods;

    // Public entry point: VerifyRootAs{Type}
    code += "func VerifyRootAs" + struct_type +
            "(buf_ []byte, opts_ *flatbuffers.VerifierOptions) error {\n";
    code += "\tv_ := flatbuffers.NewVerifier(buf_, opts_)\n";
    code += "\ttablePos_, err_ := v_.CheckUOffsetT(0)\n";
    code += "\tif err_ != nil {\n";
    code += "\t\t" + GoWrapErr(context + ": root") + "\n";
    code += "\t}\n";
    code += "\treturn verify" + struct_type + "(v_, int(tablePos_))\n";
    code += "}\n\n";

    // Exported per-table verifier for cross-package callers: Verify{Type}
    code += "func Verify" + struct_type +
            "(v_ *flatbuffers.Verifier, tablePos_ int) error {\n";
    code += "\treturn verify" + struct_type + "(v_, tablePos_)\n";
    code += "}\n\n";

    // Unexported per-table verifier: verify{Type}. A field's checks are
    // one fragment, and its required check another.
    const std::string signature =
        "func verify" + struct_type +
        "(v_ *flatbuffers.Verifier, tablePos_ int) error {\n";
    std::string prelude;
    prelude += "\tif err_ := v_.CheckTable(tablePos_); err_ != nil {\n";
    prelude += "\t\t" + GoWrapErr(context + ": table") + "\n";
    prelude += "\t}\n";
    prelude += "\tif err_ := v_.CountTable(); err_ != nil {\n";
    prelude += "\t\t" + GoWrapErr(context + ": count") + "\n";
    prelude += "\t}\n";
    prelude += "\tif err_ := v_.PushDepth(); err_ != nil {\n";
    prelude += "\t\t" + GoWrapErr(context + ": depth") + "\n";
    prelude += "\t}\n";
    prelude += "\tdefer v_.PopDepth()\n\n";

    GoFragments frags;
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.deprecated) continue;

      std::string frag;
      const std::string voffset = VtConst(struct_def, field);
      const std::string fail = GoWrapErr(context + "." + field.name);
      const std::string check_offset =
          GoWrap("\t", "if pos_, err_ := v_.CheckOffsetField(",
                 {"tablePos_", voffset}, "); err_ != nil {");

      if (IsScalar(field.value.type.base_type)) {
        // Scalar field (includes union type discriminant enum fields).
        const std::string scalar_size =
            "flatbuffers.Size" + namer_.Method(GenTypeBasic(field.value.type));
        frag += GoWrap("\t", "if err_ := v_.CheckScalarField(",
                       {"tablePos_", voffset, scalar_size}, "); err_ != nil {");
        frag += "\t\t" + fail + "\n";
        frag += "\t}\n";
      } else {
        switch (field.value.type.base_type) {
          case BASE_TYPE_STRING: {
            frag += check_offset;
            frag += "\t\t" + fail + "\n";
            frag += "\t} else if pos_ != 0 {\n";
            frag += "\t\tif err_ := v_.CheckString(pos_); err_ != nil {\n";
            frag += "\t\t\t" +
                    GoWrapErr(context + "." + field.name + ": string") + "\n";
            frag += "\t\t}\n";
            frag += "\t}\n";
            break;
          }
          case BASE_TYPE_STRUCT: {
            if (field.value.type.struct_def->fixed) {
              // Inline fixed struct — treat like a scalar block.
              const std::string struct_size =
                  StructSizeConst(struct_def, field);
              frag += GoWrap("\t", "if err_ := v_.CheckScalarField(",
                             {"tablePos_", voffset, struct_size},
                             "); err_ != nil {");
              frag += "\t\t" + fail + "\n";
              frag += "\t}\n";
            } else {
              // Nested table.
              const std::string verify_call =
                  VerifyFuncForTable(field.value.type.struct_def);
              frag += check_offset;
              frag += "\t\t" + fail + "\n";
              frag += "\t} else if pos_ != 0 {\n";
              frag += "\t\tif err_ := " + verify_call +
                      "(v_, pos_); err_ != nil {\n";
              frag += "\t\t\t" + fail + "\n";
              frag += "\t\t}\n";
              frag += "\t}\n";
            }
            break;
          }
          case BASE_TYPE_VECTOR: {
            const Type vector_type = field.value.type.VectorType();
            frag += check_offset;
            frag += "\t\t" + fail + "\n";
            frag += "\t} else if pos_ != 0 {\n";
            if (IsScalar(vector_type.base_type)) {
              const std::string elem_size = ElemSizeExpr(struct_def, field);
              frag += "\t\tif _, err_ := v_.CheckVector(pos_, " + elem_size +
                      "); err_ != nil {\n";
              frag += "\t\t\t" + fail + "\n";
              frag += "\t\t}\n";
            } else if (vector_type.base_type == BASE_TYPE_STRING) {
              // Vector of strings: verify vector bounds AND each string.
              frag +=
                  "\t\tif err_ := v_.CheckVectorOfStrings(pos_); err_ != nil "
                  "{\n";
              frag += "\t\t\t" + fail + "\n";
              frag += "\t\t}\n";
            } else if (vector_type.base_type == BASE_TYPE_STRUCT) {
              if (vector_type.struct_def->fixed) {
                // Vector of fixed structs — inline, each element has known
                // size.
                const std::string elem_size = ElemSizeExpr(struct_def, field);
                frag += "\t\tif _, err_ := v_.CheckVector(pos_, " + elem_size +
                        "); err_ != nil {\n";
                frag += "\t\t\t" + fail + "\n";
                frag += "\t\t}\n";
              } else {
                // Vector of tables.
                const std::string verify_call =
                    VerifyFuncForTable(vector_type.struct_def);
                frag += "\t\tif err_ := v_.CheckVectorOfTables(pos_, " +
                        verify_call + "); err_ != nil {\n";
                frag += "\t\t\t" + fail + "\n";
                frag += "\t\t}\n";
              }
            } else {
              // Fallback: treat as opaque scalar elements of size 1.
              frag +=
                  "\t\tif _, err_ := v_.CheckVector(pos_, 1); err_ != nil {\n";
              frag += "\t\t\t" + fail + "\n";
              frag += "\t\t}\n";
            }
            frag += "\t}\n";
            break;
          }
          case BASE_TYPE_UNION: {
            // The union is verified by a method of its own, which returns
            // early instead of nesting.
            const std::string method = "verifyField" + namer_.Field(field);
            ClaimMethod(struct_def, method);
            frag += "\tif err_ := (" + struct_type + "{})." + method +
                    "(v_, tablePos_); err_ != nil {\n\t\treturn err_\n\t}\n";
            methods += GenUnionVerifier(struct_def, field, method);
            break;
          }
          default:
            break;
        }
      }

      if (!frag.empty()) frags.push_back(frag);
      // Required field check (emitted after the content check for the field).
      if (field.IsRequired()) {
        frags.push_back(
            GoWrap("\t", "if err_ := v_.CheckRequiredField(",
                   {"tablePos_", voffset, "\"" + field.name + "\""},
                   "); err_ != nil {") +
            "\t\t" + fail + "\n\t}\n");
      }
    }

    const std::string epilogue = "\treturn nil\n";
    frags = ChunkFragments(
        frags, CostOf(prelude + epilogue), struct_def, "verifyChunk",
        [&](const std::string& name, const std::string& body) {
          return "func (" + struct_type + ") " + name +
                 "(v_ *flatbuffers.Verifier, tablePos_ int) error {\n" + body +
                 epilogue + "}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tif err_ := (" + struct_type + "{})." + name +
                 "(v_, tablePos_); err_ != nil {\n\t\treturn err_\n\t}\n";
        },
        &methods);
    code += signature + prelude + JoinFragments(frags) + epilogue;
    code += "}\n\n";
    code += methods;
  }

  // The method `method` of table `struct_def` verifying its union `field`:
  // the type and the value are both present or both absent, and the value is
  // the variant the type names. An unknown type is accepted, for forward
  // compatibility.
  std::string GenUnionVerifier(const StructDef& struct_def,
                               const FieldDef& field,
                               const std::string& method) {
    const std::string context = "verify " + struct_def.name + "." + field.name;
    const std::string fail = GoWrapErr(context);
    const EnumDef& union_enum = *field.value.type.enum_def;
    // A table may hold several fields of one union type, each with its own
    // type field, so the type field is looked up by this field's name.
    const FieldDef* type_field =
        struct_def.fields.Lookup(field.name + UnionTypeFieldSuffix());
    FLATBUFFERS_ASSERT(type_field);  // Guaranteed by ParseField().
    const std::string voffset = VtConst(struct_def, field);
    const std::string type_voffset = VtConst(struct_def, *type_field);

    std::string code = "func (" + namer_.Type(struct_def) + ") " + method +
                       "(v_ *flatbuffers.Verifier, tablePos_ int) error {\n";
    code += GoWrap(
        "\t", "if err_ := v_.CheckUnionConsistency(",
        {"tablePos_", type_voffset, voffset, "\"" + field.name + "\""},
        "); err_ != nil {");
    code += "\t\t" + fail + "\n\t}\n\n";
    code += "\tpos_, err_ := v_.CheckOffsetField(tablePos_, " + voffset + ")\n";
    code += "\tif err_ != nil {\n\t\t" + fail + "\n\t}\n\n";
    code += "\tif pos_ == 0 {\n\t\treturn nil\n\t}\n\n";
    GoFragments frags;
    for (const EnumVal* ev : union_enum.Vals()) {
      if (ev->IsZero()) continue;
      if (ev->union_type.struct_def == nullptr) continue;
      const std::string variant = WrapInNameSpaceAndTrack(
          &union_enum, namer_.EnumVariant(union_enum, *ev));
      // A struct variant is a range of bytes; a table is verified.
      const bool fixed = ev->union_type.struct_def->fixed;
      const std::string check = GoWrap(
          "\t\t",
          "if err_ := " +
              (fixed ? std::string("v_.CheckRange")
                     : VerifyFuncForTable(ev->union_type.struct_def)) +
              "(",
          {fixed ? "pos_" : "v_",
           fixed ? VariantSizeConst(struct_def, field, *ev) : "pos_"},
          "); err_ != nil {");
      frags.push_back("\tif type_ == " + variant + " {\n" + check +
                      "\t\t\t" + fail + "\n\t\t}\n\t}\n");
    }
    // The type is read, and a failure to read it reported, even when no
    // variant has a value to verify.
    code += GoWrap("\t",
                   frags.empty() ? "_, err_ = v_.ReadFieldByte("
                                 : "uType_, err_ := v_.ReadFieldByte(",
                   {"tablePos_", type_voffset}, ")");
    code += "\tif err_ != nil {\n\t\t" + fail + "\n\t}\n\n";
    const std::string enum_type = GetEnumTypeName(union_enum);
    if (!frags.empty()) code += "\ttype_ := " + enum_type + "(uType_)\n";
    // Many variants are checked in chunks, each returning the error of the
    // variant type_ names if it has it.
    const std::string struct_type = namer_.Type(struct_def);
    std::string methods;
    frags = ChunkFragments(
        frags, CostOf(code + "\treturn nil\n}\n"), struct_def, method + "Chunk",
        [&](const std::string& name, const std::string& body) {
          return GoFill("", "func (" + struct_type + ") " + name + "(",
                        {"v_ *flatbuffers.Verifier", "type_ " + enum_type,
                         "pos_ int"},
                        ") error {") +
                 body + "\treturn nil\n}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return GoWrap("\t", "if err_ := (" + struct_type + "{})." + name + "(",
                        {"v_", "type_", "pos_"}, "); err_ != nil {") +
                 "\t\treturn err_\n\t}\n";
        },
        &methods);
    code += JoinFragments(frags);
    code += "\treturn nil\n}\n\n";
    return code + methods;
  }

  // Generate table constructors, conditioned on its members' types.
  void GenTableBuilders(const StructDef& struct_def, std::string* code_ptr) {
    GetStartOfTable(struct_def, code_ptr);

    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      auto& field = **it;
      if (field.deprecated) continue;

      BuildFieldOfTable(struct_def, field, code_ptr);
      if (IsVector(field.value.type)) {
        BuildVectorOfTable(struct_def, field, code_ptr);
      }
    }

    GetEndOffsetOnTable(struct_def, code_ptr);
  }

  // Generate struct or table methods.
  void GenStruct(const StructDef& struct_def, std::string* code_ptr) {
    if (struct_def.generated) return;

    cur_name_space_ = struct_def.defined_namespace;

    GenComment(struct_def.doc_comment, code_ptr, nullptr);
    if (parser_.opts.generate_object_based_api) {
      GenNativeStruct(struct_def, code_ptr);
    }
    BeginClass(struct_def, code_ptr);
    if (!struct_def.fixed) {
      // Generate a special accessor for the table that has been declared as
      // the root type.
      NewRootTypeFromBuffer(struct_def, code_ptr);
      // Generate the root verifier entry point and per-table verifier.
      GenVerifier(struct_def, code_ptr);
    }
    // Generate the Init method that sets the field in a pre-existing
    // accessor object. This is to allow object reuse.
    InitializeExisting(struct_def, code_ptr);
    // Generate _tab accessor
    GenTableAccessor(struct_def, code_ptr);

    // Generate struct fields accessors
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      auto& field = **it;
      if (field.deprecated) continue;

      GenStructAccessor(struct_def, field, code_ptr);
      GenStructMutator(struct_def, field, code_ptr);
      // TODO(michaeltle): Support querying fixed struct by key. Currently,
      // we only support keyed tables.
      if (!struct_def.fixed && field.key) {
        GenKeyCompare(struct_def, field, code_ptr);
        GenLookupByKey(struct_def, field, code_ptr);
      }
    }

    // Generate builders
    if (struct_def.fixed) {
      // create a struct constructor function
      GenStructBuilder(struct_def, code_ptr);
    } else {
      // Create a set of functions that allow table construction.
      GenTableBuilders(struct_def, code_ptr);
    }
  }

  void GenKeyCompare(const StructDef& struct_def, const FieldDef& field,
                     std::string* code_ptr) {
    FLATBUFFERS_ASSERT(struct_def.has_key);
    FLATBUFFERS_ASSERT(field.key);
    std::string& code = *code_ptr;

    code += "func " + namer_.Type(struct_def) + "KeyCompare(";
    code += "o1_, o2_ flatbuffers.UOffsetT, buf_ []byte) bool {\n";
    // Stack-allocate the two accessors (no pointer escapes this function) to
    // avoid two heap allocations on every comparator call during a sort.
    code += "\tvar obj1_, obj2_ " + namer_.Type(struct_def) + "\n";
    code += "\tobj1_.Init(buf_, flatbuffers.UOffsetT(len(buf_))-o1_)\n";
    code += "\tobj2_.Init(buf_, flatbuffers.UOffsetT(len(buf_))-o2_)\n";
    if (IsString(field.value.type)) {
      code += "\treturn string(obj1_." + namer_.Function(field.name) + "()) < ";
      code += "string(obj2_." + namer_.Function(field.name) + "())\n";
    } else {
      code += "\treturn " +
              GoKeyLess(field.value.type,
                        "obj1_." + namer_.Function(field.name) + "()",
                        "obj2_." + namer_.Function(field.name) + "()") +
              "\n";
    }
    code += "}\n\n";
  }

  void GenLookupByKey(const StructDef& struct_def, const FieldDef& field,
                      std::string* code_ptr) {
    FLATBUFFERS_ASSERT(struct_def.has_key);
    FLATBUFFERS_ASSERT(field.key);
    std::string& code = *code_ptr;

    GenReceiver(struct_def, code_ptr);
    code += " LookupByKey(";
    code += "key_ " + NativeType(field.value.type) + ", ";
    code += "vectorLocation_ flatbuffers.UOffsetT, ";
    code += "buf_ []byte) bool {\n";
    code +=
        "\tspan_ := "
        "flatbuffers.GetUOffsetT(buf_[vectorLocation_-flatbuffers."
        "SizeUOffsetT:])\n";
    code += "\tstart_ := flatbuffers.UOffsetT(0)\n";
    if (IsString(field.value.type)) {
      code += "\tbKey_ := []byte(key_)\n";
    }
    code += "\tfor span_ != 0 {\n";
    code += "\t\tmiddle_ := span_ >> 1\n";
    code += "\t\ttableOffset_ := flatbuffers.GetIndirectOffset(buf_, ";
    code += "vectorLocation_+flatbuffers.SizeUOffsetT*(start_+middle_))\n";

    // Stack-allocate the accessor (no pointer escapes the loop) to avoid a heap
    // allocation on every step of the O(log n) binary search.
    code += "\t\tvar obj_ " + namer_.Type(struct_def) + "\n";
    code += "\t\tobj_.Init(buf_, tableOffset_)\n";

    // A tagless switch rather than an if-else chain (gocritic ifElseChain):
    // the entry is greater than the key, less than it, or the one sought.
    std::string greater;
    std::string less;
    if (IsString(field.value.type)) {
      needs_bytes_import_ = true;
      code += "\t\tswitch comp_ := bytes.Compare(obj_." +
              namer_.Function(field.name) + "(), bKey_); {\n";
      greater = "comp_ > 0";
      less = "comp_ < 0";
    } else {
      code +=
          "\t\tswitch val_ := obj_." + namer_.Function(field.name) + "(); {\n";
      greater = field.value.type.base_type == BASE_TYPE_BOOL
                    ? GoKeyLess(field.value.type, "key_", "val_")
                    : std::string("val_ > key_");
      less = GoKeyLess(field.value.type, "val_", "key_");
    }
    code += "\t\tcase " + greater + ":\n";
    code += "\t\t\tspan_ = middle_\n";
    code += "\t\tcase " + less + ":\n";
    code += "\t\t\tmiddle_++\n";
    code += "\t\t\tstart_ += middle_\n";
    code += "\t\t\tspan_ -= middle_\n";
    code += "\t\tdefault:\n";
    code += "\t\t\trcv_.Init(buf_, tableOffset_)\n";
    code += "\t\t\treturn true\n";
    code += "\t\t}\n";
    code += "\t}\n";
    code += "\treturn false\n";
    code += "}\n\n";
  }

  // Returns true if this vector field represents a map<K,V>.
  static bool IsMapField(const FieldDef& field) {
    return field.attributes.Lookup("map_entry") != nullptr;
  }

  // Returns true if this vector field represents a set<V>.
  static bool IsSetField(const FieldDef& field) {
    return field.attributes.Lookup("set_entry") != nullptr;
  }

  // Returns the key FieldDef in an auto-generated map/set entry StructDef.
  static const FieldDef *GetEntryKeyField(const StructDef& entry) {
    for (auto *f : entry.fields.vec) {
      if (f->key) return f;
    }
    return nullptr;
  }

  // Returns the value FieldDef in an auto-generated map entry StructDef.
  static const FieldDef *GetEntryValueField(const StructDef& entry) {
    return entry.fields.Lookup("value");
  }

  // Maps a FlatBuffers scalar/string type to the appropriate Go map-key type
  // string. Enums use their generated Go type name.
  std::string GoKeyType(const Type& type) {
    if (IsString(type)) return "string";
    if (type.enum_def) { return GetEnumTypeName(*type.enum_def); }
    switch (type.base_type) {
      case BASE_TYPE_BOOL:   return "bool";
      case BASE_TYPE_CHAR:   return "int8";
      case BASE_TYPE_UCHAR:  return "byte";
      case BASE_TYPE_SHORT:  return "int16";
      case BASE_TYPE_USHORT: return "uint16";
      case BASE_TYPE_INT:    return "int32";
      case BASE_TYPE_UINT:   return "uint32";
      case BASE_TYPE_LONG:   return "int64";
      case BASE_TYPE_ULONG:  return "uint64";
      default:               return "int32";
    }
  }

  // A Go expression ordering two map/set keys (or key fields) a and b the way
  // FlatBuffers sorts a keyed vector. Go has no < on bool: false sorts first.
  static std::string GoKeyLess(const Type& type, const std::string& a,
                               const std::string& b) {
    if (type.base_type == BASE_TYPE_BOOL) return "!" + a + " && " + b;
    return a + " < " + b;
  }

  void GenNativeStruct(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;

    code += "type " + NativeName(struct_def) + " struct {\n";
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.deprecated) continue;
      if (IsScalar(field.value.type.base_type) &&
          field.value.type.enum_def != nullptr &&
          field.value.type.enum_def->is_union)
        continue;
      // Map/set fields stored as vectors with auto-generated entry structs.
      if (IsVector(field.value.type) && IsMapField(field)) {
        const auto& entry = *field.value.type.struct_def;
        const auto *kf = GetEntryKeyField(entry);
        const auto *vf = GetEntryValueField(entry);
        const std::string key_go = GoKeyType(kf->value.type);
        const std::string val_go = NativeType(vf->value.type);
        code += "\t" + namer_.Field(field) + " map[" + key_go + "]" + val_go +
                " `json:\"" + field.name + ",omitempty\"`\n";
        continue;
      } else if (IsVector(field.value.type) && IsSetField(field)) {
        const auto& entry = *field.value.type.struct_def;
        const auto *kf = GetEntryKeyField(entry);
        const std::string key_go = GoKeyType(kf->value.type);
        code += "\t" + namer_.Field(field) + " map[" + key_go + "]struct{}" +
                " `json:\"" + field.name + ",omitempty\"`\n";
        continue;
      }
      code += "\t" + namer_.Field(field) + " ";
      if (field.IsScalarOptional()) {
        code += "*";
      }
      code += NativeType(field.value.type) + " `json:\"" + field.name +
              ",omitempty\"`" + "\n";
    }
    code += "}\n\n";

    if (!struct_def.fixed) {
      GenNativeTablePack(struct_def, code_ptr);
      GenNativeTableUnPack(struct_def, code_ptr);
    } else {
      GenNativeStructPack(struct_def, code_ptr);
      GenNativeStructUnPack(struct_def, code_ptr);
    }
    if (parser_.opts.go_gen_json) GenNativeJSON(struct_def, code_ptr);
  }

  void GenNativeUnion(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;

    std::string& code = *code_ptr;
    code += "type " + NativeName(enum_def) + " struct {\n";
    code += "\tType " + namer_.Type(enum_def) + "\n";
    code += "\tValue any\n";
    code += "}\n\n";
  }

  // Union dispatch is a sequence of guarded returns, one per variant,
  // instead of a switch over the union's type: an enum switch would have to
  // list NONE (exhaustive) or be a single case (gocritic), and a sequence can
  // be split into chunks the way a table's fields are.

  void GenNativeUnionPack(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;

    std::string& code = *code_ptr;
    code += "func (t_ *" + NativeName(enum_def) +
            ") Pack(builder_ *flatbuffers.Builder) flatbuffers.UOffsetT {\n";
    code += "\tif t_ == nil {\n\t\treturn 0\n\t}\n";

    // A Value that is not the Type's variant is a programming error, as the
    // unchecked assertion this replaces made it: it still panics.
    GoFragments frags;
    for (const EnumVal* ev : enum_def.Vals()) {
      if (ev->IsZero()) continue;
      const std::string native = NativeType(ev->union_type);
      // The message is split in two if one line would be too long.
      const std::string variant = enum_def.name + "." + ev->name + ": ";
      const std::string wanted = "Value is not " + native;
      std::string panic = "\t\t\tpanic(\"" + variant + wanted + "\")\n";
      if (panic.size() - 1 > kGoMaxLineLength) {
        panic = "\t\t\tpanic(\"" + variant + "\" +\n\t\t\t\t\"" + wanted + "\")\n";
      }
      frags.push_back("\tif t_.Type == " + namer_.EnumVariant(enum_def, *ev) +
                      " {\n\t\tv_, ok_ := t_.Value.(" + native +
                      ")\n\t\tif !ok_ {\n" + panic +
                      "\t\t}\n\n\t\treturn v_.Pack(builder_)\n\t}\n");
    }
    // A chunk returns the offset of the variant it packed, or 0 if it has
    // not the Type's variant (or the Value is a nil pointer, which packs as
    // 0 too, and no later chunk has the Type's variant either).
    std::string methods;
    frags = ChunkFragments(
        frags, CostOf(std::string("\tif t_ == nil {\n\t\treturn 0\n\t}\n") +
                      "\treturn 0\n"),
        enum_def, "packChunk",
        [&](const std::string& name, const std::string& body) {
          return "func (t_ *" + NativeName(enum_def) + ") " + name +
                 "(builder_ *flatbuffers.Builder) flatbuffers.UOffsetT {\n" +
                 body + "\treturn 0\n}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tif off_ := t_." + name +
                 "(builder_); off_ != 0 {\n\t\treturn off_\n\t}\n";
        },
        &methods);
    code += JoinFragments(frags);
    code += "\treturn 0\n";
    code += "}\n\n";
    code += methods;
  }

  void GenNativeUnionUnPack(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;

    std::string& code = *code_ptr;

    code += "func (rcv_ " + namer_.Type(enum_def) +
            ") UnPack(table_ flatbuffers.Table) *" + NativeName(enum_def) +
            " {\n";
    GoFragments frags;
    for (const EnumVal* ev : enum_def.Vals()) {
      if (ev->IsZero()) continue;
      const std::string variant = namer_.EnumVariant(enum_def, *ev);
      frags.push_back(
          "\tif rcv_ == " + variant + " {\n\t\tvar x_ " +
          WrapInNameSpaceAndTrack(ev->union_type.struct_def,
                                  ev->union_type.struct_def->name) +
          "\n\t\tx_.Init(table_.Bytes, table_.Pos)\n\n" +
          GoWrap("\t\t",
                 "return &" +
                     WrapInNameSpaceAndTrack(&enum_def, NativeName(enum_def)) +
                     "{",
                 {"Type: " + variant, "Value: x_.UnPack()"}, "}") +
          "\t}\n");
    }
    // A chunk returns the variant it unpacked, or nil.
    std::string methods;
    const std::string native =
        WrapInNameSpaceAndTrack(&enum_def, NativeName(enum_def));
    frags = ChunkFragments(
        frags, CostOf(std::string("\treturn nil\n")), enum_def, "unPackChunk",
        [&](const std::string& name, const std::string& body) {
          return "func (rcv_ " + namer_.Type(enum_def) + ") " + name +
                 "(table_ flatbuffers.Table) *" + native + " {\n" + body +
                 "\treturn nil\n}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tif t_ := rcv_." + name +
                 "(table_); t_ != nil {\n\t\treturn t_\n\t}\n";
        },
        &methods);
    code += JoinFragments(frags);
    code += "\treturn nil\n";
    code += "}\n\n";
    code += methods;
  }

  void GenUnionMatch(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;

    std::string& code = *code_ptr;
    const std::string native_name = NativeName(enum_def);

    code += "// Match dispatches to the appropriate callback based on the union variant.\n";
    code += "// Each callback receives the correctly typed value. If the variant is NONE\n";
    code += "// or unrecognized, no callback is invoked.\n";
    // The callbacks, one per variant, fill their lines: funlen counts the
    // lines of the signature.
    std::vector<std::pair<std::string, std::string>> callbacks;
    std::vector<std::string> params;
    for (const EnumVal* ev : enum_def.Vals()) {
      if (ev->IsZero()) continue;
      callbacks.emplace_back("on" + namer_.Variant(*ev) + "_",
                             "func(" + NativeType(ev->union_type) + ")");
      params.push_back(callbacks.back().first + " " + callbacks.back().second);
    }
    const std::string signature =
        GoFill("", "func (t_ *" + native_name + ") Match(", params, ") {");
    GoFragments frags;
    for (const EnumVal* ev : enum_def.Vals()) {
      if (ev->IsZero()) continue;
      // The condition goes on to a second line if one is too long.
      const std::string guard = "if v_, ok_ := t_.Value.(" +
                                NativeType(ev->union_type) + "); ok_ &&";
      const std::string test =
          "t_.Type == " + namer_.EnumVariant(enum_def, *ev) + " {\n";
      const std::string line = "\t" + guard + " " + test;
      frags.push_back(
          (line.size() - 1 <= kGoMaxLineLength ? line
                                               : "\t" + guard + "\n\t\t" + test) +
          "\t\ton" + namer_.Variant(*ev) + "_(v_)\n\t}\n");
    }
    // A chunk takes the callbacks of its variants.
    const auto used = [&](const std::string& body) {
      std::vector<std::pair<std::string, std::string>> in_body;
      for (const auto& callback : callbacks) {
        for (const char* next : {"(", ",", ")"}) {
          if (body.find(callback.first + next) != std::string::npos) {
            in_body.push_back(callback);
            break;
          }
        }
      }
      return in_body;
    };
    std::string methods;
    frags = ChunkFragments(
        frags,
        CostOf(signature + "\tif t_ == nil {\n\t\treturn\n\t}\n}\n"),
        enum_def, "matchChunk",
        [&](const std::string& name, const std::string& body) {
          std::vector<std::string> chunk_params;
          for (const auto& callback : used(body)) {
            chunk_params.push_back(callback.first + " " + callback.second);
          }
          return GoFill("", "func (t_ *" + native_name + ") " + name + "(",
                        chunk_params, ") {") +
                 body + "}\n\n";
        },
        [&](const std::string& name, const std::string& body) {
          std::vector<std::string> args;
          for (const auto& callback : used(body)) args.push_back(callback.first);
          return GoFill("\t", "t_." + name + "(", args, ")");
        },
        &methods);
    code += signature;
    code += "\tif t_ == nil {\n\t\treturn\n\t}\n";
    code += JoinFragments(frags);
    code += "}\n\n";
    code += methods;
  }

  // The method packField<F> of a table's Object API type, which packs the
  // vector, map or set `field` and returns its offset, or 0 for nil.
  std::string GenPackFieldMethod(const StructDef& struct_def,
                                 const FieldDef& field,
                                 const std::string& method) {
    const std::string struct_type = namer_.Type(struct_def);
    const std::string field_field = namer_.Field(field);
    const std::string field_var = namer_.Variable(field);
    const std::string offsets = field_var + "Offsets_";
    const std::string length = field_var + "Length_";
    std::string code = "func (t_ *" + NativeName(struct_def) + ") " + method +
                       "(builder_ *flatbuffers.Builder) flatbuffers.UOffsetT {\n";
    code += "\tif t_." + field_field + " == nil {\n\t\treturn 0\n\t}\n\n";
    if (IsMapField(field) || IsSetField(field)) {
      // A map or a set is a vector of entry tables sorted by key.
      const auto& entry = *field.value.type.struct_def;
      const auto* kf = GetEntryKeyField(entry);
      const std::string entry_type = WrapInNameSpaceAndTrack(
          field.value.type.struct_def, field.value.type.struct_def->name);
      const std::string key_go = GoKeyType(kf->value.type);
      const std::string kf_fn = namer_.Function(*kf);
      const bool key_is_string = IsString(kf->value.type);
      std::string items;  // the slice of entries, in key order
      std::string key;    // an entry's key in the loop over items
      std::string build;  // offsets built before an entry's table starts
      std::string value;  // the statement adding an entry's value
      if (IsMapField(field)) {
        needs_sort_import_ = true;
        const auto* vf = GetEntryValueField(entry);
        const std::string val_go = NativeType(vf->value.type);
        const std::string vf_fn = namer_.Function(*vf);
        items = field_var + "Entries_";
        key = "e_.k";
        // One field per line: gofmt expands a one-line struct type, and the
        // blank-line pass must see the shape gofmt leaves.
        code += "\ttype " + field_var + "KV_ struct {\n\t\tk " + key_go +
                "\n\t\tv " + val_go + "\n\t}\n";
        code += "\t" + items + " := make([]" + field_var + "KV_, 0, len(t_." +
                field_field + "))\n";
        code += "\tfor k_, v_ := range t_." + field_field + " {\n";
        code += "\t\t" + items + " = append(" + items + ", " + field_var +
                "KV_{k_, v_})\n";
        code += "\t}\n";
        code += GoSortSlice(
            "\t", items,
            GoKeyLess(kf->value.type, items + "[i_].k", items + "[j_].k"));
        const bool val_is_string = IsString(vf->value.type);
        const bool val_is_table =
            vf->value.type.base_type == BASE_TYPE_STRUCT &&
            !vf->value.type.struct_def->fixed;
        if (val_is_string) {
          build = "\t\tvalOffset_ := builder_.CreateString(e_.v)\n";
        } else if (val_is_table) {
          build = "\t\tvalOffset_ := e_.v.Pack(builder_)\n";
        }
        if (val_is_string || val_is_table) {
          value = entry_type + "Add" + vf_fn + "(builder_, valOffset_)";
        } else if (IsStruct(vf->value.type)) {
          // A struct value is stored inline, so it is built inside the entry.
          value = entry_type + "Add" + vf_fn + "(builder_, e_.v.Pack(builder_))";
        } else {
          value = entry_type + "Add" + vf_fn + "(builder_, e_.v)";
        }
      } else {
        items = field_var + "Keys_";
        key = "k_";
        code += "\t" + items + " := make([]" + key_go + ", 0, len(t_." +
                field_field + "))\n";
        code += "\tfor k_ := range t_." + field_field + " {\n";
        code += "\t\t" + items + " = append(" + items + ", k_)\n";
        code += "\t}\n";
        if (kf->value.type.base_type == BASE_TYPE_BOOL) {
          // bool is not ordered in Go: false sorts first.
          needs_sort_import_ = true;
          code += GoSortSlice(
              "\t", items,
              GoKeyLess(kf->value.type, items + "[i_]", items + "[j_]"));
        } else {
          needs_slices_import_ = true;
          code += "\tslices.Sort(" + items + ")\n";
        }
      }
      if (key_is_string) {
        build = "\t\tkeyOffset_ := builder_.CreateString(" + key + ")\n" + build;
      }
      code += "\t" + length + " := len(" + items + ")\n";
      code += "\t" + offsets + " := make([]flatbuffers.UOffsetT, " + length +
              ")\n";
      code += "\tfor i_, " + std::string(IsMapField(field) ? "e_" : "k_") +
              " := range " + items + " {\n";
      code += build;
      code += "\t\t" + entry_type + "Start(builder_)\n";
      code += "\t\t" + entry_type + "Add" + kf_fn + "(builder_, " +
              (key_is_string ? "keyOffset_" : key) + ")\n";
      if (!value.empty()) code += "\t\t" + value + "\n";
      code += "\t\t" + offsets + "[i_] = " + entry_type + "End(builder_)\n";
      code += "\t}\n";
      // The vector is built back to front.
      code += "\t" + struct_type + "Start" + namer_.Function(field) +
              "Vector(builder_, " + length + ")\n";
      code += "\tfor i_ := " + length + " - 1; i_ >= 0; i_-- {\n";
      code += "\t\tbuilder_.PrependUOffsetT(" + offsets + "[i_])\n";
      code += "\t}\n";
    } else {
      const Type& type = field.value.type;
      code += "\t" + length + " := len(t_." + field_field + ")\n";
      const bool offsets_first =
          type.element == BASE_TYPE_STRING ||
          (type.element == BASE_TYPE_STRUCT && !type.struct_def->fixed);
      if (offsets_first) {
        // Strings and tables are built before the vector that refers to them.
        code += "\t" + offsets + " := make([]flatbuffers.UOffsetT, " + length +
                ")\n";
        code += "\tfor j_ := range " + length + " {\n";
        code += "\t\t" + offsets + "[j_] = " +
                (type.element == BASE_TYPE_STRING
                     ? "builder_.CreateString(t_." + field_field + "[j_])"
                     : "t_." + field_field + "[j_].Pack(builder_)") +
                "\n";
        code += "\t}\n";
      }
      code += "\t" + struct_type + "Start" + namer_.Function(field) +
              "Vector(builder_, " + length + ")\n";
      code += "\tfor j_ := " + length + " - 1; j_ >= 0; j_-- {\n";
      if (IsScalar(type.element)) {
        code += "\t\tbuilder_.Prepend" +
                namer_.Method(GenTypeBasic(type.VectorType())) + "(" +
                CastToBaseType(type.VectorType(),
                               "t_." + field_field + "[j_]") +
                ")\n";
      } else if (type.element == BASE_TYPE_STRUCT && type.struct_def->fixed) {
        code += "\t\tt_." + field_field + "[j_].Pack(builder_)\n";
      } else {
        code += "\t\tbuilder_.PrependUOffsetT(" + offsets + "[j_])\n";
      }
      code += "\t}\n";
    }
    code += "\n\treturn builder_.EndVector(" + length + ")\n}\n\n";
    return code;
  }

  // Pack of a table's Object API type. The strings, vectors, tables and
  // unions the table refers to are built first, each giving an offset; then
  // the table is started and every field added. Each step is a fragment.
  // When the fragments are more than one function may hold, they are
  // chunked into packChunk<N> methods, and the offsets go from step to step
  // in a struct, packOffsets<Type>, instead of local variables. The bytes
  // written are the same either way.
  void GenNativeTablePack(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string struct_type = namer_.Type(struct_def);
    const std::string native_type = NativeName(struct_def);
    const std::string offsets_type = "packOffsets" + struct_type;
    std::string field_methods;

    // The fields with offsets, and for each the expression of its offset
    // and the fragments building it, as locals (`inline`) or in o_.
    struct Offset {
      const FieldDef* field;
      std::string local;   // xOffset_
      std::string member;  // o_.X
    };
    std::vector<Offset> offset_fields;
    GoFragments build_inline;
    GoFragments build_struct;
    for (const FieldDef* field : struct_def.fields.vec) {
      if (field->deprecated) continue;
      const Type& type = field->value.type;
      if (IsScalar(type.base_type)) continue;
      if (type.base_type == BASE_TYPE_STRUCT && type.struct_def->fixed) {
        continue;  // built inline, inside the table
      }
      const std::string field_field = namer_.Field(*field);
      Offset offset = {field, namer_.Variable(*field) + "Offset_",
                       "o_." + field_field};
      offset_fields.push_back(offset);
      // An empty optional string, and a nil byte vector, are not written.
      std::string test;
      std::string create;
      std::string value;
      if (IsString(type)) {
        create = "builder_.CreateString(t_." + field_field + ")";
        if (!field->IsRequired()) test = "t_." + field_field + " != \"\"";
      } else if (IsVector(type) && type.element == BASE_TYPE_UCHAR &&
                 type.enum_def == nullptr) {
        create = "builder_.CreateByteString(t_." + field_field + ")";
        test = "t_." + field_field + " != nil";
      } else if (IsVector(type)) {
        const std::string method = "packField" + field_field;
        ClaimMethod(struct_def, method);
        field_methods += GenPackFieldMethod(struct_def, *field, method);
        value = "t_." + method + "(builder_)";
      } else if (type.base_type == BASE_TYPE_STRUCT ||
                 type.base_type == BASE_TYPE_UNION) {
        value = "t_." + field_field + ".Pack(builder_)";
      } else {
        FLATBUFFERS_ASSERT(0);
      }
      if (!test.empty()) {
        build_inline.push_back("\t" + offset.local +
                               " := flatbuffers.UOffsetT(0)\n\tif " + test +
                               " {\n\t\t" + offset.local + " = " + create +
                               "\n\t}\n");
        build_struct.push_back("\tif " + test + " {\n\t\t" + offset.member +
                               " = " + create + "\n\t}\n");
      } else {
        if (value.empty()) value = create;
        build_inline.push_back("\t" + offset.local + " := " + value + "\n");
        build_struct.push_back("\t" + offset.member + " = " + value + "\n");
      }
    }

    // The fragments adding the fields, with offsets taken from `local` or
    // `member`.
    const auto adds = [&](bool in_struct) {
      GoFragments frags = {"\t" + struct_type + "Start(builder_)\n"};
      size_t next = 0;
      for (const FieldDef* field : struct_def.fields.vec) {
        if (field->deprecated) continue;
        const Type& type = field->value.type;
        const std::string field_field = namer_.Field(*field);
        const std::string add = struct_type + "Add" + namer_.Function(*field);
        if (IsScalar(type.base_type)) {
          // A union's type is added with its value.
          if (type.enum_def != nullptr && type.enum_def->is_union) continue;
          if (field->IsScalarOptional()) {
            frags.push_back("\tif t_." + field_field + " != nil {\n\t\t" + add +
                            "(builder_, *t_." + field_field + ")\n\t}\n");
          } else {
            frags.push_back("\t" + add + "(builder_, t_." + field_field +
                            ")\n");
          }
          continue;
        }
        if (type.base_type == BASE_TYPE_STRUCT && type.struct_def->fixed) {
          frags.push_back(GoWrap("\t", add + "(",
                                 {"builder_", "t_." + field_field +
                                                  ".Pack(builder_)"},
                                 ")"));
          continue;
        }
        const Offset& offset = offset_fields[next++];
        FLATBUFFERS_ASSERT(offset.field == field);
        if (type.base_type == BASE_TYPE_UNION) {
          frags.push_back("\tif t_." + field_field + " != nil {\n\t\t" +
                          struct_type + "Add" +
                          namer_.Method(field->name + UnionTypeFieldSuffix()) +
                          "(builder_, t_." + field_field + ".Type)\n\t}\n");
        }
        frags.push_back(GoWrap(
            "\t", add + "(",
            {"builder_", in_struct ? offset.member : offset.local}, ")"));
      }
      return frags;
    };

    const std::string head = "func (t_ *" + native_type +
                             ") Pack(builder_ *flatbuffers.Builder) "
                             "flatbuffers.UOffsetT {\n";
    const std::string prelude = "\tif t_ == nil {\n\t\treturn 0\n\t}\n\n";
    const std::string epilogue = "\treturn " + struct_type + "End(builder_)\n";
    GoFragments frags = build_inline;
    const GoFragments inline_adds = adds(false);
    frags.insert(frags.end(), inline_adds.begin(), inline_adds.end());
    GoCost cost = CostOf(frags);
    cost += CostOf(prelude + epilogue);
    if (GoCostFits(cost, GoChunkBudget())) {
      code += head + prelude + JoinFragments(frags) + epilogue + "}\n\n";
      code += field_methods;
      return;
    }

    std::string chunk_methods;
    const bool has_offsets = !offset_fields.empty();
    std::string declare;
    if (has_offsets) {
      ClaimName(struct_def, offsets_type);
      // One short line for the name, which may be long already.
      code += "// " + offsets_type + " holds the offsets Pack builds\n";
      code += "// before it starts the table.\n";
      code += "type " + offsets_type + " struct {\n";
      for (const Offset& offset : offset_fields) {
        code += "\t" + namer_.Field(*offset.field) +
                " flatbuffers.UOffsetT\n";
      }
      code += "}\n\n";
      declare = "\to_ := &" + offsets_type + "{}\n";
    }
    frags = build_struct;
    const GoFragments struct_adds = adds(true);
    frags.insert(frags.end(), struct_adds.begin(), struct_adds.end());
    frags = ChunkFragments(
        frags, CostOf(prelude + declare + epilogue), struct_def, "packChunk",
        [&](const std::string& name, const std::string& body) {
          std::string params = "builder_ *flatbuffers.Builder";
          if (has_offsets) {
            // A chunk that only adds scalars has no use for the offsets.
            const bool uses = body.find("o_.") != std::string::npos ||
                              body.find(", o_)") != std::string::npos;
            params += std::string(", ") + (uses ? "o_" : "_") + " *" +
                      offsets_type;
          }
          return "func (t_ *" + native_type + ") " + name + "(" + params +
                 ") {\n" + body + "}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tt_." + name + "(builder_" +
                 std::string(has_offsets ? ", o_" : "") + ")\n";
        },
        &chunk_methods);
    code += head + prelude + declare + JoinFragments(frags) + epilogue +
            "}\n\n";
    code += chunk_methods + field_methods;
  }

  // The statement unpacking table field `field` into t_, the Object API
  // value. A field that needs a loop or a branch (a vector, a map, a set or
  // a union) is unpacked by a method unPackField<F> of its own, which is
  // added to `methods`, and the statement calls it.
  std::string UnPackFieldStmt(const StructDef& struct_def,
                              const FieldDef& field, std::string* methods) {
    const std::string field_field = namer_.Field(field);
    const std::string field_var = namer_.Variable(field);
    const std::string length = field_var + "Length_";
    const Type& type = field.value.type;
    if (IsScalar(type.base_type)) {
      return "t_." + field_field + " = rcv_." + field_field + "()";
    }
    if (IsString(type)) {
      return "t_." + field_field + " = string(rcv_." + field_field + "())";
    }
    if (IsVector(type) && type.element == BASE_TYPE_UCHAR &&
        type.enum_def == nullptr) {
      return "t_." + field_field + " = rcv_." + field_field + "Bytes()";
    }
    if (type.base_type == BASE_TYPE_STRUCT) {
      return "t_." + field_field + " = rcv_." + field_field + "(nil).UnPack()";
    }

    std::string body;
    if (IsVector(type) && (IsMapField(field) || IsSetField(field))) {
      const auto& entry = *type.struct_def;
      const auto* kf = GetEntryKeyField(entry);
      const std::string entry_type =
          WrapInNameSpaceAndTrack(type.struct_def, type.struct_def->name);
      const std::string key_go = GoKeyType(kf->value.type);
      // A string key or value needs a conversion.
      const std::string key_expr =
          IsString(kf->value.type) ? "string(x_." + namer_.Method(*kf) + "())"
                                   : "x_." + namer_.Method(*kf) + "()";
      std::string val_go = "struct{}";
      std::string val_expr = "struct{}{}";
      if (IsMapField(field)) {
        const auto* vf = GetEntryValueField(entry);
        val_go = NativeType(vf->value.type);
        if (IsString(vf->value.type)) {
          val_expr = "string(x_." + namer_.Method(*vf) + "())";
        } else if (vf->value.type.base_type == BASE_TYPE_STRUCT) {
          val_expr = "x_." + namer_.Method(*vf) + "(nil).UnPack()";
        } else {
          val_expr = "x_." + namer_.Method(*vf) + "()";
        }
      }
      body += "\t" + length + " := rcv_." + field_field + "Length()\n";
      body += "\tt_." + field_field + " = make(map[" + key_go + "]" + val_go +
              ", " + length + ")\n";
      body += "\tfor j_ := range " + length + " {\n";
      body += "\t\tx_ := " + entry_type + "{}\n";
      body += "\t\trcv_." + field_field + "(&x_, j_)\n";
      body += "\t\tt_." + field_field + "[" + key_expr + "] = " + val_expr +
              "\n";
      body += "\t}\n";
    } else if (IsVector(type)) {
      body += "\t" + length + " := rcv_." + field_field + "Length()\n";
      body += "\tt_." + field_field + " = make(" + NativeType(type) + ", " +
              length + ")\n";
      body += "\tfor j_ := range " + length + " {\n";
      if (type.element == BASE_TYPE_STRUCT) {
        body += "\t\tx_ := " +
                WrapInNameSpaceAndTrack(type.struct_def,
                                        type.struct_def->name) +
                "{}\n";
        body += "\t\trcv_." + field_field + "(&x_, j_)\n";
      }
      body += "\t\tt_." + field_field + "[j_] = ";
      if (IsScalar(type.element)) {
        body += "rcv_." + field_field + "(j_)";
      } else if (type.element == BASE_TYPE_STRING) {
        body += "string(rcv_." + field_field + "(j_))";
      } else if (type.element == BASE_TYPE_STRUCT) {
        body += "x_.UnPack()";
      } else {
        // TODO(iceboy): Support vector of unions.
        FLATBUFFERS_ASSERT(0);
      }
      body += "\n\t}\n";
    } else if (type.base_type == BASE_TYPE_UNION) {
      const std::string field_table = field_var + "Table_";
      body += "\t" + field_table + " := flatbuffers.Table{}\n";
      body += "\tif rcv_." + namer_.Method(field) + "(&" + field_table +
              ") {\n";
      body += "\t\tt_." + field_field + " = rcv_." +
              namer_.Method(field.name + UnionTypeFieldSuffix()) +
              "().UnPack(" + field_table + ")\n";
      body += "\t}\n";
    } else {
      FLATBUFFERS_ASSERT(0);
    }
    const std::string method = "unPackField" + field_field;
    ClaimMethod(struct_def, method);
    GenReceiver(struct_def, methods);
    *methods += " " + method + "(t_ *" + NativeName(struct_def) + ") {\n" +
                body + "}\n\n";
    return "rcv_." + method + "(t_)";
  }

  // UnPackTo, UnPack and UnpackFields of a table, each unpacking a field
  // with the statement of UnPackFieldStmt.
  void GenNativeTableUnPack(const StructDef& struct_def,
                            std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string struct_type = namer_.Type(struct_def);
    const std::string native_type = NativeName(struct_def);
    std::string field_methods;
    std::string chunk_methods;

    // A union's type field is unpacked with the union.
    std::vector<std::pair<const FieldDef*, std::string>> stmts;
    for (const FieldDef* field : struct_def.fields.vec) {
      if (field->deprecated) continue;
      if (IsScalar(field->value.type.base_type) &&
          field->value.type.enum_def != nullptr &&
          field->value.type.enum_def->is_union) {
        continue;
      }
      stmts.emplace_back(field,
                         UnPackFieldStmt(struct_def, *field, &field_methods));
    }

    GoFragments frags;
    for (const auto& stmt : stmts) frags.push_back("\t" + stmt.second + "\n");
    frags = ChunkFragments(
        frags, GoCost(), struct_def, "unPackChunk",
        [&](const std::string& name, const std::string& body) {
          std::string method;
          GenReceiver(struct_def, &method);
          return method + " " + name + "(t_ *" + native_type + ") {\n" + body +
                 "}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\trcv_." + name + "(t_)\n";
        },
        &chunk_methods);
    GenReceiver(struct_def, code_ptr);
    code += " UnPackTo(t_ *" + native_type + ") {\n" + JoinFragments(frags) +
            "}\n\n";

    GenReceiver(struct_def, code_ptr);
    code += " UnPack() *" + native_type + " {\n";
    code += "\tif rcv_ == nil {\n\t\treturn nil\n\t}\n";
    code += "\tt_ := &" + native_type + "{}\n";
    code += "\trcv_.UnPackTo(t_)\n";
    code += "\treturn t_\n";
    code += "}\n\n";

    // Exported field-name tokens for UnpackFields. Callers select fields with
    // these compile-checked constants instead of raw schema-name strings;
    // passing an unknown/misspelled name would otherwise silently populate
    // nothing. Each constant's value is the schema field name UnpackFields
    // matches on.
    {
      std::string consts;
      for (const auto& stmt : stmts) {
        consts += "\t" + struct_type + "Field" + namer_.Field(*stmt.first) +
                  " = \"" + stmt.first->name + "\"\n";
      }
      if (!consts.empty()) { code += "const (\n" + consts + ")\n\n"; }
    }

    frags.clear();
    for (const auto& stmt : stmts) {
      frags.push_back("\tif fieldSet_[" + struct_type + "Field" +
                      namer_.Field(*stmt.first) + "] {\n\t\t" + stmt.second +
                      "\n\t}\n");
    }
    const std::string prelude =
        "\tt_ := &" + native_type + "{}\n" +
        "\tfieldSet_ := make(map[string]bool, len(fields_))\n" +
        "\tfor _, f_ := range fields_ {\n\t\tfieldSet_[f_] = true\n\t}\n";
    const std::string epilogue = "\treturn t_\n";
    frags = ChunkFragments(
        frags, CostOf(prelude + epilogue), struct_def, "unpackFieldsChunk",
        [&](const std::string& name, const std::string& body) {
          std::string method;
          GenReceiver(struct_def, &method);
          return method + " " + name + "(t_ *" + native_type +
                 ", fieldSet_ map[string]bool) {\n" + body + "}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\trcv_." + name + "(t_, fieldSet_)\n";
        },
        &chunk_methods);
    code += "// UnpackFields returns a partial *" + native_type +
            " with only the named fields populated.\n";
    code += "// Fields not in the list are left at their zero/default values.\n";
    code += "// This avoids materializing the entire table tree. Pass the\n";
    code += "// generated " + struct_type +
            "Field* constants rather than raw strings.\n";
    GenReceiver(struct_def, code_ptr);
    code += " UnpackFields(fields_ ...string) *" + native_type + " {\n" +
            prelude + JoinFragments(frags) + epilogue + "}\n\n";

    code += chunk_methods + field_methods;
  }

  void GenNativeStructPack(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;

    code += "func (t_ *" + NativeName(struct_def) +
            ") Pack(builder_ *flatbuffers.Builder) flatbuffers.UOffsetT {\n";
    code += "\tif t_ == nil {\n\t\treturn 0\n\t}\n";
    StructPackGuards(struct_def, "", code_ptr);
    std::vector<std::string> args = {"builder_"};
    StructPackArgs(struct_def, "", &args);
    code += GoWrap("\t", "return Create" + namer_.Type(struct_def) + "(", args,
                   ")");
    code += "}\n";
  }

  void StructPackArgs(const StructDef& struct_def, const char* nameprefix,
                      std::vector<std::string>* args) {
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.value.type.base_type == BASE_TYPE_STRUCT) {
        StructPackArgs(*field.value.type.struct_def,
                       (nameprefix + namer_.Field(field) + ".").c_str(), args);
      } else {
        args->push_back(std::string("t_.") + nameprefix + namer_.Field(field));
      }
    }
  }

  // Emits nil-guards for nested struct fields before they are flattened into the
  // CreateX(...) call. Nested structs are mandatory inline members in the binary
  // layout, but the Object API represents them as pointers; a hand-built *T that
  // leaves one nil would otherwise dereference nil in Pack. Substituting the zero
  // value matches what the field would occupy in the buffer.
  void StructPackGuards(const StructDef& struct_def, const std::string& nameprefix,
                        std::string* code_ptr) {
    std::string& code = *code_ptr;
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.value.type.base_type == BASE_TYPE_STRUCT) {
        const std::string path = nameprefix + namer_.Field(field);
        code += "\tif t_." + path + " == nil {\n";
        code +=
            "\t\tt_." + path + " = &" +
            WrapInNameSpaceAndTrack(field.value.type.struct_def,
                                    NativeName(*field.value.type.struct_def)) +
            "{}\n";
        code += "\t}\n";
        StructPackGuards(*field.value.type.struct_def, path + ".", code_ptr);
      }
    }
  }

  void GenNativeStructUnPack(const StructDef& struct_def,
                             std::string* code_ptr) {
    std::string& code = *code_ptr;

    GenReceiver(struct_def, code_ptr);
    code += " UnPackTo(t_ *" + NativeName(struct_def) + ") {\n";
    for (auto it = struct_def.fields.vec.begin();
         it != struct_def.fields.vec.end(); ++it) {
      const FieldDef& field = **it;
      if (field.value.type.base_type == BASE_TYPE_STRUCT) {
        code += "\tt_." + namer_.Field(field) + " = rcv_." +
                namer_.Method(field) + "(nil).UnPack()\n";
      } else {
        code += "\tt_." + namer_.Field(field) + " = rcv_." +
                namer_.Method(field) + "()\n";
      }
    }
    code += "}\n\n";

    GenReceiver(struct_def, code_ptr);
    code += " UnPack() *" + NativeName(struct_def) + " {\n";
    code += "\tif rcv_ == nil {\n\t\treturn nil\n\t}\n";
    code += "\tt_ := &" + NativeName(struct_def) + "{}\n";
    code += "\trcv_.UnPackTo(t_)\n";
    code += "\treturn t_\n";
    code += "}\n\n";
  }

  // Generate enum declarations.
  void GenEnum(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;

    auto max_name_length = MaxNameLength(enum_def);
    cur_name_space_ = enum_def.defined_namespace;

    GenComment(enum_def.doc_comment, code_ptr, nullptr);
    GenEnumType(enum_def, code_ptr);
    BeginEnum(code_ptr);
    for (auto it = enum_def.Vals().begin(); it != enum_def.Vals().end(); ++it) {
      const EnumVal& ev = **it;
      GenComment(ev.doc_comment, code_ptr, nullptr, "\t");
      EnumMember(enum_def, ev, max_name_length, code_ptr);
    }
    EndEnum(code_ptr);

    // The variant names, used by both maps, are constants: goconst reports
    // a string literal repeated across a package's enums.
    {
      std::string& code = *code_ptr;
      code += "const (\n";
      for (const EnumVal* ev : enum_def.Vals()) {
        ClaimName(enum_def, EnumNameConst(enum_def, *ev));
        code +=
            "\t" + EnumNameConst(enum_def, *ev) + " = \"" + ev->name + "\"\n";
      }
      code += ")\n\n";
    }

    BeginEnumNames(enum_def, code_ptr);
    for (auto it = enum_def.Vals().begin(); it != enum_def.Vals().end(); ++it) {
      const EnumVal& ev = **it;
      EnumNameMember(enum_def, ev, code_ptr);
    }
    EndEnumNames(code_ptr);

    BeginEnumValues(enum_def, code_ptr);
    for (auto it = enum_def.Vals().begin(); it != enum_def.Vals().end(); ++it) {
      auto& ev = **it;
      EnumValueMember(enum_def, ev, code_ptr);
    }
    EndEnumValues(code_ptr);

    EnumStringer(enum_def, code_ptr);
  }

  // Returns the function name that is able to read a value of the given type.
  std::string GenGetter(const Type& type) {
    switch (type.base_type) {
      case BASE_TYPE_STRING:
        return "rcv_._tab.ByteVector";
      case BASE_TYPE_UNION:
        return "rcv_._tab.Union";
      case BASE_TYPE_VECTOR:
        return GenGetter(type.VectorType());
      default:
        return "rcv_._tab.Get" + namer_.Function(GenTypeBasic(type));
    }
  }

  // Returns the method name for use with add/put calls.
  std::string GenMethod(const FieldDef& field) {
    return IsScalar(field.value.type.base_type)
               ? namer_.Method(GenTypeBasic(field.value.type))
               : (IsStruct(field.value.type) ? "Struct" : "UOffsetT");
  }

  std::string GenTypeBasic(const Type& type) {
    // clang-format off
    static const char *ctypename[] = {
      #define FLATBUFFERS_TD(ENUM, IDLTYPE, CTYPE, JTYPE, GTYPE, ...) \
        #GTYPE,
        FLATBUFFERS_GEN_TYPES(FLATBUFFERS_TD)
      #undef FLATBUFFERS_TD
    };
    // clang-format on
    return ctypename[type.base_type];
  }

  std::string GenTypePointer(const Type& type) {
    switch (type.base_type) {
      case BASE_TYPE_STRING:
        return "[]byte";
      case BASE_TYPE_VECTOR:
        return GenTypeGet(type.VectorType());
      case BASE_TYPE_STRUCT:
        return WrapInNameSpaceAndTrack(type.struct_def, type.struct_def->name);
      case BASE_TYPE_UNION:
        // fall through
      default:
        return "*flatbuffers.Table";
    }
  }

  std::string GenTypeGet(const Type& type) {
    if (type.enum_def != nullptr) {
      return GetEnumTypeName(*type.enum_def);
    }
    return IsScalar(type.base_type) ? GenTypeBasic(type) : GenTypePointer(type);
  }

  std::string TypeName(const FieldDef& field) {
    std::string prefix;
    if (field.IsScalarOptional()) {
      prefix = "*";
    }
    return prefix + GenTypeGet(field.value.type);
  }

  // If type is an enum, returns value with a cast to the enum type, otherwise
  // returns value as-is.
  std::string CastToEnum(const Type& type, std::string value) {
    if (type.enum_def == nullptr) {
      return value;
    } else {
      return GenTypeGet(type) + "(" + value + ")";
    }
  }

  // If type is an enum, returns value with a cast to the enum base type,
  // otherwise returns value as-is.
  std::string CastToBaseType(const Type& type, std::string value) {
    if (type.enum_def == nullptr) {
      return value;
    } else {
      return GenTypeBasic(type) + "(" + value + ")";
    }
  }

  // ── Canonical JSON (--go-json) ───────────────────────────────────────
  //
  // Every Object API type gets methods reading and writing canonical
  // FlatBuffers JSON through the flatbuffers runtime (go/json_canonical.go):
  // the format flatc's own JSON parser and printer use, with defaults, empty
  // strings and empty collections omitted. Schema reflection
  // (ReflectToCanonicalJSON) writes through the same runtime, so both give
  // the same bytes for the same message.

  std::string json_error_;

  // Package-level identifiers generated so far, per Go package (its
  // directory), with the definition each was generated for. See ClaimName.
  std::map<std::string, std::map<std::string, std::string>> claimed_names_;
  std::string name_error_;
  // Set when a generated function cannot be kept inside the lint limits.
  std::string layout_error_;

  void JSONUnsupported(const StructDef& struct_def, const FieldDef& field,
                       const std::string& what) {
    if (json_error_.empty()) {
      json_error_ = struct_def.name + "." + field.name +
                    ": --go-json does not support " + what;
    }
  }

  // The definition name flatc --jsonschema gives a type.
  static std::string JSONSchemaDefinition(const Definition& def) {
    std::string name;
    for (const auto& component : def.defined_namespace->components) {
      name += component + "_";
    }
    return name + def.name;
  }

  std::string JSONEnumNames(const EnumDef& enum_def) {
    return WrapInNameSpaceAndTrack(&enum_def, "EnumNames" + enum_def.name);
  }

  std::string JSONEnumValues(const EnumDef& enum_def) {
    return WrapInNameSpaceAndTrack(&enum_def,
                                   "EnumValues" + namer_.Type(enum_def));
  }

  static bool IsJSONBitFlags(const EnumDef& enum_def) {
    return enum_def.attributes.Lookup("bit_flags") != nullptr;
  }

  // Like all generated code (see the note above needs_sort_import_), the JSON
  // methods give every receiver, parameter and local a trailing underscore.

  // A Go statement writing `expr`, a scalar, string, struct or table of
  // `type` as the Object API holds it, to the JSONWriter w_.
  std::string GenJSONWrite(const Type& type, const std::string& expr) {
    const bool int64_strings = parser_.opts.json_int64_as_string;
    if (type.enum_def != nullptr && IsScalar(type.base_type)) {
      // A 64-bit value no variant names is a 64-bit number, quoted under
      // --json-int64-as-string like any other.
      const bool quoted = int64_strings && (type.base_type == BASE_TYPE_LONG ||
                                            type.base_type == BASE_TYPE_ULONG);
      std::string call = IsJSONBitFlags(*type.enum_def)
                             ? "flatbuffers.WriteJSONBitFlags"
                             : "flatbuffers.WriteJSONEnum";
      if (quoted) call += "Quoted";
      return call + "(w_, " + expr + ", " + JSONEnumNames(*type.enum_def) + ")";
    }
    switch (type.base_type) {
      case BASE_TYPE_BOOL:
        return "w_.Bool(" + expr + ")";
      case BASE_TYPE_CHAR:
      case BASE_TYPE_SHORT:
      case BASE_TYPE_INT:
        return "w_.Int(int64(" + expr + "))";
      case BASE_TYPE_UCHAR:
      case BASE_TYPE_USHORT:
      case BASE_TYPE_UINT:
        return "w_.Uint(uint64(" + expr + "))";
      case BASE_TYPE_LONG:
        return std::string(int64_strings ? "w_.IntString(" : "w_.Int(") +
               expr + ")";
      case BASE_TYPE_ULONG:
        return std::string(int64_strings ? "w_.UintString(" : "w_.Uint(") +
               expr + ")";
      case BASE_TYPE_FLOAT:
        return "w_.Float32(" + expr + ")";
      case BASE_TYPE_DOUBLE:
        return "w_.Float64(" + expr + ")";
      case BASE_TYPE_STRING:
        return "w_.String(" + expr + ")";
      case BASE_TYPE_STRUCT:
        return expr + ".WriteFlatJSON(w_)";
      default:
        FLATBUFFERS_ASSERT(0);
        return "";
    }
  }

  // Go statements reading the JSON value `src`, located by the JSON Pointer
  // expression `ptr`, into `lhs`: a scalar, string, struct or table of
  // `type`. A failure runs `fail`, a statement returning err_ wrapped.
  std::string GenJSONRead(const Type& type, const std::string& lhs,
                          const std::string& src, const std::string& ptr,
                          const std::string& fail, const std::string& indent) {
    // The call reading the value: `fn` followed by `args`, of which the
    // pointer is the second.
    std::string fn;
    std::vector<std::string> args = {src, ptr};
    std::string head;
    std::string tail = "); err_ != nil {";
    std::string before;
    if (type.enum_def != nullptr && IsScalar(type.base_type)) {
      fn = IsJSONBitFlags(*type.enum_def) ? "flatbuffers.JSONBitFlags("
                                          : "flatbuffers.JSONEnum(";
      args.push_back(JSONEnumValues(*type.enum_def));
    } else if (type.base_type == BASE_TYPE_BOOL) {
      fn = "flatbuffers.JSONBool(";
    } else if (IsFloat(type.base_type)) {
      fn = "flatbuffers.JSONFloat[" + GenTypeBasic(type) + "](";
    } else if (IsInteger(type.base_type)) {
      fn = "flatbuffers.JSONInt[" + GenTypeBasic(type) + "](";
    } else if (IsString(type)) {
      fn = "flatbuffers.JSONString(";
    } else if (type.base_type == BASE_TYPE_STRUCT) {
      const std::string native =
          WrapInNameSpaceAndTrack(type.struct_def, NativeName(*type.struct_def));
      before = indent + lhs + " = &" + native + "{}\n";
      fn = lhs + ".UnmarshalFlatJSONValue(";
      head = "if err_ := ";
    } else {
      FLATBUFFERS_ASSERT(0);
      return "";
    }
    if (head.empty()) head = "if " + lhs + ", err_ = ";
    head += fn;
    // A call too long for one line names its pointer first, then, if still
    // too long, takes one argument per line.
    std::string line = GoWrap(indent, head, args, tail);
    if (line.find('\n') != line.size() - 1 && args[1] != "p_") {
      before += indent + "p_ := " + args[1] + "\n";
      args[1] = "p_";
      line = GoWrap(indent, head, args, tail);
    }
    return before + line + indent + "\t" + fail + "\n" + indent + "}\n";
  }

  // The keys of a map or set field, in FlatBuffers key order.
  std::string GenJSONSortedKeys(const FieldDef& key_field,
                                const std::string& expr) {
    return key_field.value.type.base_type == BASE_TYPE_BOOL
               ? "flatbuffers.JSONBoolMapKeys(" + expr + ")"
               : "flatbuffers.JSONMapKeys(" + expr + ")";
  }

  // A map key `k_` spelled as a JSON property name.
  std::string GenJSONKeyText(const Type& key_type) {
    if (IsString(key_type)) return "k_";
    if (key_type.enum_def != nullptr) {
      return std::string(IsJSONBitFlags(*key_type.enum_def)
                             ? "flatbuffers.JSONBitFlagsKey(k_, "
                             : "flatbuffers.JSONEnumKey(k_, ") +
             JSONEnumNames(*key_type.enum_def) + ")";
    }
    if (key_type.base_type == BASE_TYPE_BOOL) {
      return "flatbuffers.JSONBoolKeyText(k_)";
    }
    return "flatbuffers.JSONIntegerKey(k_)";
  }

  // Go statements parsing map key text `k_` (at pointer `p_`) into `key_`.
  std::string GenJSONKeyParse(const Type& key_type, const std::string& fail,
                              const std::string& indent) {
    if (IsString(key_type)) return indent + "key_ := k_\n";
    std::string call;
    if (key_type.enum_def != nullptr) {
      call = std::string(IsJSONBitFlags(*key_type.enum_def)
                             ? "flatbuffers.JSONBitFlags(k_, p_, "
                             : "flatbuffers.JSONEnum(k_, p_, ") +
             JSONEnumValues(*key_type.enum_def) + ")";
    } else if (key_type.base_type == BASE_TYPE_BOOL) {
      call = "flatbuffers.JSONBoolKey(k_, p_)";
    } else {
      call = "flatbuffers.JSONInt[" + GoKeyType(key_type) + "](k_, p_)";
    }
    return indent + "key_, err_ := " + call + "\n" + indent +
           "if err_ != nil {\n" + indent + "\t" + fail + "\n" + indent + "}\n";
  }

  // The Go condition under which a scalar table field differs from its
  // default and so is written. NaN equals nothing, itself included, so a NaN
  // default is matched by math.IsNaN instead of !=.
  std::string GenJSONNotDefault(const StructDef& struct_def,
                                const FieldDef& field, const std::string& f) {
    if (IsFloat(field.value.type.base_type) &&
        StringIsFlatbufferNan(field.value.constant)) {
      needs_math_import_ = true;
      return "!math.IsNaN(float64(" + f + "))";
    }
    return f + " != " + DefaultValue(struct_def, field);
  }

  // Removes one tab from the start of each line of `code`, for a block
  // moved out of the if that held it.
  static std::string GoDedent(const std::string& code) {
    std::string out;
    std::stringstream lines(code);
    std::string line;
    while (std::getline(lines, line)) {
      out += (!line.empty() && line[0] == '\t' ? line.substr(1) : line) + "\n";
    }
    return out;
  }

  // The fragment writing table or struct field `field` of t_ to the
  // JSONWriter w_. A vector, map or set is written by a method
  // writeJSONField<F> of its own, added to `methods`.
  void GenJSONWriteField(const StructDef& struct_def, const FieldDef& field,
                         std::string* code_ptr, std::string* methods) {
    std::string& code = *code_ptr;
    const Type& type = field.value.type;
    if (field.deprecated) return;
    // A union's type field is written together with the union.
    if (type.base_type == BASE_TYPE_UTYPE) return;
    const std::string f = "t_." + namer_.Field(field);
    const std::string key = "\"" + field.name + "\"";
    const std::string write_key = "w_.Key(" + key + ")\n";

    if (field.IsScalarOptional()) {
      code += "\tif " + f + " != nil {\n\t\t" + write_key + "\t\t" +
              GenJSONWrite(type, "*" + f) + "\n\t}\n";
    } else if (IsScalar(type.base_type)) {
      if (struct_def.fixed) {
        code += "\t" + write_key + "\t" + GenJSONWrite(type, f) + "\n";
      } else {
        code += "\tif " + GenJSONNotDefault(struct_def, field, f) + " {\n\t\t" +
                write_key + "\t\t" + GenJSONWrite(type, f) + "\n\t}\n";
      }
    } else if (IsString(type)) {
      if (field.IsRequired()) {
        code += "\t" + write_key + "\t" + GenJSONWrite(type, f) + "\n";
      } else {
        code += "\tif " + f + " != \"\" {\n\t\t" + write_key + "\t\t" +
                GenJSONWrite(type, f) + "\n\t}\n";
      }
    } else if (type.base_type == BASE_TYPE_STRUCT) {
      if (struct_def.fixed) {
        code += "\t" + write_key + "\t" + GenJSONWrite(type, f) + "\n";
      } else if (field.IsRequired()) {
        // A required table or struct that is missing cannot be packed
        // either; JSON has no spelling for it but an error.
        code += "\tif " + f + " == nil {\n\t\tw_.Fail(flatbuffers.JSONErrorf(" +
                "\"\", \"required member " + field.name +
                " is missing\"))\n\t} else {\n\t\t" + write_key + "\t\t" +
                GenJSONWrite(type, f) + "\n\t}\n";
      } else {
        code += "\tif " + f + " != nil {\n\t\t" + write_key + "\t\t" +
                GenJSONWrite(type, f) + "\n\t}\n";
      }
    } else if (type.base_type == BASE_TYPE_UNION) {
      // A union with no value is no union, as UnPack reads one: a type
      // without a value, or a variant this code does not know, unpacks nil.
      code += "\tif " + f + " != nil && " + f + ".Type != 0 && " + f +
              ".Value != nil {\n";
      code += "\t\tw_.Key(\"" + field.sibling_union_field->name + "\")\n";
      code += "\t\t" + f + ".WriteFlatJSONType(w_)\n";
      code += "\t\t" + write_key + "\t\t" + f + ".WriteFlatJSONValue(w_)\n\t}\n";
    } else if (IsVector(type)) {
      const bool is_map = IsMapField(field);
      const bool is_set = IsSetField(field);
      std::string body;
      if (is_map || is_set) {
        const auto& entry = *type.struct_def;
        const FieldDef* kf = GetEntryKeyField(entry);
        body += is_map ? "\t\tw_.BeginObject()\n" : "\t\tw_.BeginArray()\n";
        body += "\n\t\tfor _, k_ := range " + GenJSONSortedKeys(*kf, f) +
                " {\n";
        if (is_map) {
          const FieldDef* vf = GetEntryValueField(entry);
          body += "\t\t\tw_.MapKey(" + GenJSONKeyText(kf->value.type) + ")\n";
          body += "\t\t\t" + GenJSONWrite(vf->value.type, f + "[k_]") + "\n";
        } else {
          body += "\t\t\t" + GenJSONWrite(kf->value.type, "k_") + "\n";
        }
        body += "\t\t}\n\n";
        body += is_map ? "\t\tw_.EndObject()\n" : "\t\tw_.EndArray()\n";
      } else {
        body += "\t\tw_.BeginArray()\n\n\t\tfor _, e_ := range " + f + " {\n";
        body += "\t\t\t" + GenJSONWrite(type.VectorType(), "e_") + "\n";
        body += "\t\t}\n\n\t\tw_.EndArray()\n";
      }
      const std::string method = "writeJSONField" + namer_.Field(field);
      ClaimMethod(struct_def, method);
      *methods += "func (t_ *" + NativeName(struct_def) + ") " + method +
                  "(w_ *flatbuffers.JSONWriter) {\n\t" + write_key +
                  GoDedent(body) + "}\n\n";
      const std::string call = "t_." + method + "(w_)\n";
      if (field.IsRequired()) {
        code += "\t" + call;
      } else {
        code += "\tif len(" + f + ") > 0 {\n\t\t" + call + "\t}\n";
      }
    }
  }

  // The fragment reading table or struct field `field` of t_ from the JSON
  // object m_. A vector, map or set is read by a method readJSONField<F> of
  // its own, added to `methods`.
  void GenJSONReadField(const StructDef& struct_def, const FieldDef& field,
                        std::string* code_ptr, std::string* methods) {
    std::string& code = *code_ptr;
    const Type& type = field.value.type;
    if (field.deprecated) return;
    if (type.base_type == BASE_TYPE_UTYPE) return;
    const std::string f = "t_." + namer_.Field(field);
    const std::string key = "\"" + field.name + "\"";
    const std::string fp = "flatbuffers.JSONPointer(pointer_, " + key + ")";
    const bool required = field.IsRequired() || struct_def.fixed;
    // Errors are wrapped with "unmarshal <Type>.<field>", in schema names.
    const std::string context =
        "unmarshal " + struct_def.name + "." + field.name;
    const std::string fail = GoWrapErr(context);
    const std::string missing =
        required
            ? " else {\n\t\t" +
                  GoWrapErr(context,
                            "flatbuffers.JSONRequired(pointer_, " + key + ")") +
                  "\n\t}\n"
            : "\n";

    if (type.base_type == BASE_TYPE_UNION) {
      code += "\tif " + f + ", err_ = " +
              WrapInNameSpaceAndTrack(
                  type.enum_def,
                  "Unmarshal" + namer_.Type(*type.enum_def) + "FlatJSON") +
              "(m_, pointer_, \"" + field.sibling_union_field->name + "\", " +
              key + "); err_ != nil {\n\t\t" + fail + "\n\t}\n";
      return;
    }

    code += "\tif x_, ok_ := flatbuffers.JSONMember(m_, " + key + "); ok_ {\n";
    if (field.IsScalarOptional()) {
      code += "\t\tvar value_ " + NativeType(type) + "\n";
      code += GenJSONRead(type, "value_", "x_", fp, fail, "\t\t");
      code += "\t\t" + f + " = &value_\n";
    } else if (!IsVector(type)) {
      code += GenJSONRead(type, f, "x_", fp, fail, "\t\t");
    } else {
      // A vector, a map or a set: read by its method, the code below
      // written one tab deeper, as if inside the if.
      const std::string outer = code;
      code.clear();
      if (IsMapField(field)) {
        const auto& entry = *type.struct_def;
        const FieldDef* kf = GetEntryKeyField(entry);
        const FieldDef* vf = GetEntryValueField(entry);
        code += "\t\tfp_ := " + fp + "\n\n";
        code += "\t\to_, err_ := flatbuffers.JSONObject(x_, fp_)\n";
        code += "\t\tif err_ != nil {\n\t\t\t" + fail + "\n\t\t}\n\n";
        code += "\t\t" + f + " = make(map[" + GoKeyType(kf->value.type) + "]" +
                NativeType(vf->value.type) + ", len(o_))\n\n";
        // Two spellings of one key ("1" and "01") collapse to the last in
        // sorted order, as two entries with one key do in UnPack.
        code += "\t\tfor _, k_ := range flatbuffers.JSONSortedKeys(o_) {\n";
        code += "\t\t\tp_ := flatbuffers.JSONPointer(fp_, k_)\n";
        code += GenJSONKeyParse(kf->value.type, fail, "\t\t\t");
        code += "\n\t\t\tvar value_ " + NativeType(vf->value.type) + "\n";
        code += "\t\t\tif e_, ok_ := flatbuffers.JSONMember(o_, k_); ok_ {\n";
        code +=
            GenJSONRead(vf->value.type, "value_", "e_", "p_", fail, "\t\t\t\t");
        code += "\t\t\t}\n\n";
        code += "\t\t\t" + f + "[key_] = value_\n\t\t}\n";
      } else if (IsSetField(field)) {
        const FieldDef* kf = GetEntryKeyField(*type.struct_def);
        code += "\t\tfp_ := " + fp + "\n\n";
        code += "\t\ta_, err_ := flatbuffers.JSONArray(x_, fp_)\n";
        code += "\t\tif err_ != nil {\n\t\t\t" + fail + "\n\t\t}\n\n";
        code += "\t\t" + f + " = make(map[" + GoKeyType(kf->value.type) +
                "]struct{}, len(a_))\n\n";
        code += "\t\tfor i_, e_ := range a_ {\n";
        code += "\t\t\tvar key_ " + GoKeyType(kf->value.type) + "\n";
        code +=
            GenJSONRead(kf->value.type, "key_", "e_",
                        "flatbuffers.JSONIndexPointer(fp_, i_)", fail, "\t\t\t");
        code += "\t\t\t" + f + "[key_] = struct{}{}\n\t\t}\n";
      } else {
        code += "\t\tfp_ := " + fp + "\n\n";
        code += "\t\ta_, err_ := flatbuffers.JSONArray(x_, fp_)\n";
        code += "\t\tif err_ != nil {\n\t\t\t" + fail + "\n\t\t}\n\n";
        code += "\t\t" + f + " = make(" + NativeType(type) + ", len(a_))\n\n";
        code += "\t\tfor i_, e_ := range a_ {\n";
        code +=
            GenJSONRead(type.VectorType(), f + "[i_]", "e_",
                        "flatbuffers.JSONIndexPointer(fp_, i_)", fail, "\t\t\t");
        code += "\t\t}\n";
      }
      const std::string method = "readJSONField" + namer_.Field(field);
      ClaimMethod(struct_def, method);
      *methods += "func (t_ *" + NativeName(struct_def) + ") " + method +
                  "(x_ any, pointer_ string) error {\n" + GoDedent(code) +
                  "\n\treturn nil\n}\n\n";
      code = outer + "\t\tif err_ := t_." + method +
             "(x_, pointer_); err_ != nil {\n\t\t\treturn err_\n\t\t}\n";
    }
    code += "\t}" + missing;
  }

  void GenNativeJSON(const StructDef& struct_def, std::string* code_ptr) {
    std::string& code = *code_ptr;
    const std::string native = NativeName(struct_def);

    std::vector<std::string> members = {"m_", "pointer_"};
    for (const FieldDef* field : struct_def.fields.vec) {
      const Type& type = field->value.type;
      members.push_back("\"" + field->name + "\"");
      if (field->deprecated) continue;
      if (IsArray(type)) JSONUnsupported(struct_def, *field, "fixed-size arrays");
      if (field->nested_flatbuffer) {
        JSONUnsupported(struct_def, *field, "nested_flatbuffer");
      }
      if (field->flexbuffer) JSONUnsupported(struct_def, *field, "flexbuffer");
      if (IsVector(type) && type.element == BASE_TYPE_UNION) {
        JSONUnsupported(struct_def, *field, "vectors of unions");
      }
      if (field->offset64) {
        JSONUnsupported(struct_def, *field, "64-bit offsets (offset64)");
      }
    }
    if (!json_error_.empty()) return;

    code += "// FlatJSONSchema names the JSON Schema definition flatc --jsonschema\n";
    code += "// generates for " + struct_def.name + ": its file, and its name there.\n";
    code += "func (*" + native + ") FlatJSONSchema() (string, string) {\n";
    code += "\tconst file_ = \"" + StripExtension(StripPath(struct_def.file)) +
            ".schema.json\"\n";
    code += "\treturn file_, \"" + JSONSchemaDefinition(struct_def) + "\"\n";
    code += "}\n\n";

    code += "// MarshalFlatJSON returns t as canonical FlatBuffers JSON.\n";
    code += "func (t_ *" + native + ") MarshalFlatJSON() ([]byte, error) {\n";
    code += "\tw_ := flatbuffers.NewJSONWriter()\n\tt_.WriteFlatJSON(w_)\n\n";
    code += "\tb_, err_ := w_.Bytes()\n";
    code += "\tif err_ != nil {\n\t\t" +
            GoWrapErr("marshal " + struct_def.name, "err_", "nil, ") +
            "\n\t}\n\n";
    code += "\treturn b_, nil\n}\n\n";

    // Each field is written and read by a fragment, and the fragments are
    // chunked into writeJSONChunk<N> and readJSONChunk<N> methods when one
    // function cannot hold them.
    std::string methods;
    std::string field_methods;
    GoFragments writes;
    GoFragments reads;
    for (const FieldDef* field : struct_def.fields.vec) {
      std::string write;
      GenJSONWriteField(struct_def, *field, &write, &field_methods);
      if (!write.empty()) writes.push_back(write);
      std::string read;
      GenJSONReadField(struct_def, *field, &read, &field_methods);
      if (!read.empty()) reads.push_back(read);
    }

    code += "// WriteFlatJSON writes t to w_ as canonical FlatBuffers JSON.\n";
    const std::string write_prelude =
        "\tif t_ == nil {\n\t\tw_.Null()\n\n\t\treturn\n\t}\n\n"
        "\tw_.BeginObject()\n";
    const std::string write_epilogue = "\tw_.EndObject()\n";
    writes = ChunkFragments(
        writes, CostOf(write_prelude + write_epilogue), struct_def,
        "writeJSONChunk",
        [&](const std::string& name, const std::string& body) {
          return "func (t_ *" + native + ") " + name +
                 "(w_ *flatbuffers.JSONWriter) {\n" + body + "}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tt_." + name + "(w_)\n";
        },
        &methods);
    code += "func (t_ *" + native + ") WriteFlatJSON(w_ *flatbuffers.JSONWriter) {\n";
    code += write_prelude + JoinFragments(writes) + write_epilogue + "}\n\n";

    code += "// UnmarshalFlatJSON replaces t with the value the canonical FlatBuffers\n";
    code += "// JSON in data_ describes; an absent scalar takes its schema default.\n";
    code += "func (t_ *" + native + ") UnmarshalFlatJSON(data_ []byte) error {\n";
    code += "\tv_, err_ := flatbuffers.ParseJSON(data_)\n";
    code += "\tif err_ != nil {\n\t\t" +
            GoWrapErr("unmarshal " + struct_def.name) + "\n\t}\n\n";
    code += "\treturn t_.UnmarshalFlatJSONValue(v_, \"\")\n}\n\n";

    // t_ starts from its zero value with the schema's defaults set.
    std::vector<std::string> defaults;
    if (!struct_def.fixed) {
      for (const FieldDef* field : struct_def.fields.vec) {
        const Type& type = field->value.type;
        if (field->deprecated || field->IsScalarOptional() ||
            !IsScalar(type.base_type) || type.base_type == BASE_TYPE_UTYPE) {
          continue;
        }
        const std::string constant = GenConstant(*field);
        if (constant == "0" || constant == "false" || constant == "0.0") {
          continue;
        }
        defaults.push_back(namer_.Field(*field) + ": " +
                           DefaultValue(struct_def, *field));
      }
    }
    std::string read_prelude =
        "\tm_, err_ := flatbuffers.JSONObject(v_, pointer_)\n";
    read_prelude += "\tif err_ != nil {\n\t\t" +
                    GoWrapErr("unmarshal " + struct_def.name) + "\n\t}\n\n";
    read_prelude +=
        GoFill("\t", "err_ = flatbuffers.JSONCheckMembers(", members, ")");
    read_prelude += "\tif err_ != nil {\n\t\t" +
                    GoWrapErr("unmarshal " + struct_def.name) + "\n\t}\n\n";
    read_prelude += GoFill("\t", "*t_ = " + native + "{", defaults, "}");
    read_prelude += "\n";
    const std::string read_epilogue = "\n\treturn nil\n";
    reads = ChunkFragments(
        reads, CostOf(read_prelude + read_epilogue), struct_def,
        "readJSONChunk",
        [&](const std::string& name, const std::string& body) {
          // A field read into t_ assigns the error to a shared err_.
          const bool assigns = body.find(", err_ = ") != std::string::npos;
          return "func (t_ *" + native + ") " + name +
                 "(m_ map[string]any, pointer_ string) error {\n" +
                 (assigns ? "\tvar err_ error\n\n" : "") + body +
                 "\n\treturn nil\n}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tif err_ := t_." + name +
                 "(m_, pointer_); err_ != nil {\n\t\treturn err_\n\t}\n";
        },
        &methods);
    code += "// UnmarshalFlatJSONValue is UnmarshalFlatJSON for a value\n";
    code += "// flatbuffers.ParseJSON has already parsed; pointer_ locates it in errors.\n";
    code += "func (t_ *" + native +
            ") UnmarshalFlatJSONValue(v_ any, pointer_ string) error {\n";
    code += read_prelude + JoinFragments(reads) + read_epilogue + "}\n\n";
    code += methods + field_methods;
  }

  void GenNativeUnionJSON(const EnumDef& enum_def, std::string* code_ptr) {
    if (enum_def.generated) return;
    std::string& code = *code_ptr;
    const std::string native = NativeName(enum_def);
    const std::string type_name = namer_.Type(enum_def);
    bool has_variants = false;
    for (const EnumVal* ev : enum_def.Vals()) {
      if (!ev->IsZero()) has_variants = true;
    }

    code += "// WriteFlatJSONType writes the union's type as its variant name.\n";
    code += "func (t_ *" + native +
            ") WriteFlatJSONType(w_ *flatbuffers.JSONWriter) {\n";
    code += "\tflatbuffers.WriteJSONEnum(w_, t_.Type, EnumNames" + enum_def.name +
            ")\n}\n\n";

    code += "// WriteFlatJSONValue writes the union's value; the enclosing table\n";
    code += "// writes its type.\n";
    code += "func (t_ *" + native +
            ") WriteFlatJSONValue(w_ *flatbuffers.JSONWriter) {\n";
    // The value is written by its Go type, so a type two variants share is
    // tested once.
    GoFragments writes;
    std::set<std::string> seen;
    for (const EnumVal* ev : enum_def.Vals()) {
      if (ev->IsZero()) continue;
      const std::string variant = NativeType(ev->union_type);
      if (!seen.insert(variant).second) continue;
      writes.push_back("\tif v_, ok_ := t_.Value.(" + variant +
                       "); ok_ {\n\t\tv_.WriteFlatJSON(w_)\n\n\t\treturn\n\t}\n");
    }
    const std::string fail_write = "\tw_.Fail(flatbuffers.JSONErrorf(\"\", \"union " +
                                   enum_def.name + " holds %T\", t_.Value))\n";
    GoCost write_cost = CostOf(writes);
    write_cost += CostOf(fail_write);
    if (GoCostFits(write_cost, GoChunkBudget())) {
      code += JoinFragments(writes) + fail_write + "}\n\n";
    } else {
      // Too many variants for one function: an unexported method writes
      // the value and says whether it did, through chunks that each say
      // the same.
      for (std::string& write : writes) {
        const std::string bare = "\t\treturn\n";
        write.replace(write.rfind(bare), bare.size(), "\t\treturn true\n");
      }
      std::string methods;
      const std::string writer = "writeFlatJSONValue";
      ClaimMethod(enum_def, writer);
      writes = ChunkFragments(
          writes, CostOf(std::string("\treturn false\n")), enum_def,
          "writeJSONValueChunk",
          [&](const std::string& name, const std::string& body) {
            return "func (t_ *" + native + ") " + name +
                   "(w_ *flatbuffers.JSONWriter) bool {\n" + body +
                   "\treturn false\n}\n\n";
          },
          [&](const std::string& name, const std::string&) {
            return "\tif t_." + name + "(w_) {\n\t\treturn true\n\t}\n";
          },
          &methods);
      code += "\tif !t_." + writer + "(w_) {\n\t" + fail_write + "\t}\n}\n\n";
      code += "// " + writer +
              " writes the union's value and reports whether its type is one\n";
      code += "// a variant holds.\n";
      code += "func (t_ *" + native + ") " + writer +
              "(w_ *flatbuffers.JSONWriter) bool {\n" + JoinFragments(writes) +
              "\treturn false\n}\n\n";
      code += methods;
    }

    // The exported reader returns (nil, nil) for no union, as it always has;
    // the unexported one it calls says so with an explicit flag, so no
    // function returns a nil value with a nil error (nilnil).
    const std::string reader = "unmarshal" + type_name + "FlatJSON";
    ClaimName(enum_def, reader);
    code += "// Unmarshal" + type_name +
            "FlatJSON reads the union held by the members typeKey_\n";
    code += "// (the variant name) and valueKey_ (its value) of the object m_. A\n";
    code += "// type with no value, or no type at all, reads as no union.\n";
    code += "func Unmarshal" + type_name +
            "FlatJSON(m_ map[string]any, pointer_, typeKey_, valueKey_ string) (*" +
            native + ", error) {\n";
    code += "\tu_, _, err_ := " + reader +
            "(m_, pointer_, typeKey_, valueKey_)\n\n";
    code += "\treturn u_, err_\n}\n\n";

    code += "// " + reader +
            " is Unmarshal" + type_name + "FlatJSON, and also says whether\n";
    code += "// there is a union.\n";
    code += "func " + reader +
            "(m_ map[string]any, pointer_, typeKey_, valueKey_ string) (*" +
            native + ", bool, error) {\n";
    code += "\ttv_, hasType_ := flatbuffers.JSONMember(m_, typeKey_)\n";
    code += std::string("\t") + (has_variants ? "value_" : "_") +
            ", hasValue_ := flatbuffers.JSONMember(m_, valueKey_)\n\n";
    // Errors are wrapped with "unmarshal <Union>", in the schema's name.
    const std::string context = "unmarshal " + enum_def.name;
    const std::string fail = GoWrapErr(context, "err_", "nil, false, ");
    code += "\tif !hasType_ {\n\t\tif hasValue_ {\n";
    code +=
        "\t\t\terr_ := "
        "flatbuffers.JSONErrorf(flatbuffers.JSONPointer(pointer_, valueKey_), "
        "\"union value without %s\", typeKey_)\n";
    code += "\t\t\t" + fail + "\n";
    code += "\t\t}\n\n\t\treturn nil, false, nil\n\t}\n\n";
    code += "\ttyp_, err_ := flatbuffers.JSONEnum(tv_, flatbuffers.JSONPointer(pointer_, typeKey_), EnumValues" +
            type_name + ")\n";
    code += "\tif err_ != nil {\n\t\t" + fail + "\n\t}\n\n";
    code += "\tif !hasValue_ {\n\t\treturn nil, false, nil\n\t}\n\n";
    code += "\tvp_ := flatbuffers.JSONPointer(pointer_, valueKey_)\n\n";
    GoFragments reads;
    for (const EnumVal* ev : enum_def.Vals()) {
      const std::string constant = namer_.EnumVariant(enum_def, *ev);
      if (ev->IsZero()) {
        reads.push_back(
            "\tif typ_ == " + constant + " {\n\t\t" +
            GoWrapErr(context,
                      "flatbuffers.JSONErrorf(vp_, \"union value under NONE\")",
                      "nil, false, ") +
            "\n\t}\n");
        continue;
      }
      const std::string variant = NativeType(ev->union_type);  // "*Pkg.FooT"
      reads.push_back(
          "\tif typ_ == " + constant + " {\n\t\tx_ := &" + variant.substr(1) +
          "{}\n\t\tif err_ := x_.UnmarshalFlatJSONValue(value_, vp_); err_ != "
          "nil {\n\t\t\t" +
          fail + "\n\t\t}\n\n\t\treturn &" + native +
          "{Type: typ_, Value: x_}, true, nil\n\t}\n");
    }
    // A chunk reads the variant typ_ names, if it has it: it returns the
    // union and true, or an error; otherwise nil, false and no error.
    std::string chunks;
    const std::string tail =
        "\terr_ = flatbuffers.JSONErrorf(flatbuffers.JSONPointer(pointer_, "
        "typeKey_), \"%d is not a variant of " +
        enum_def.name + "\", typ_)\n\n\t" + fail + "\n";
    const size_t prelude_at = code.rfind("func " + reader + "(");
    reads = ChunkFragments(
        reads, CostOf(code.substr(prelude_at) + tail), enum_def,
        reader + "Chunk",
        [&](const std::string& name, const std::string& body) {
          return GoFill("",
                        "func " + name + "(",
                        {"typ_ " + type_name, "value_ any", "vp_ string"},
                        ") (*" + native + ", bool, error) {") +
                 body + "\treturn nil, false, nil\n}\n\n";
        },
        [&](const std::string& name, const std::string&) {
          return "\tif u_, ok_, err_ := " + name +
                 "(typ_, value_, vp_); ok_ || err_ != nil {\n\t\treturn u_, "
                 "ok_, err_\n\t}\n";
        },
        &chunks, false);
    code += JoinFragments(reads);
    code += tail + "}\n\n";
    code += chunks;
  }

  std::string GenConstant(const FieldDef& field) {
    if (field.IsScalarOptional()) {
      return "nil";
    }
    switch (field.value.type.base_type) {
      case BASE_TYPE_BOOL:
        return field.value.constant == "0" ? "false" : "true";
      case BASE_TYPE_FLOAT:
      case BASE_TYPE_DOUBLE: {
        const std::string float_type =
            field.value.type.base_type == BASE_TYPE_FLOAT ? "float32"
                                                          : "float64";
        if (StringIsFlatbufferNan(field.value.constant)) {
          needs_math_import_ = true;
          return float_type + "(math.NaN())";
        } else if (StringIsFlatbufferPositiveInfinity(field.value.constant)) {
          needs_math_import_ = true;
          return float_type + "(math.Inf(1))";
        } else if (StringIsFlatbufferNegativeInfinity(field.value.constant)) {
          needs_math_import_ = true;
          return float_type + "(math.Inf(-1))";
        }
        return field.value.constant;
      }
      default:
        return field.value.constant;
    }
  }

  std::string NativeName(const StructDef& struct_def) const {
    return namer_.ObjectType(struct_def);
  }

  std::string NativeName(const EnumDef& enum_def) const {
    return namer_.ObjectType(enum_def);
  }

  std::string NativeType(const Type& type) {
    if (IsScalar(type.base_type)) {
      if (type.enum_def == nullptr) {
        return GenTypeBasic(type);
      } else {
        return GetEnumTypeName(*type.enum_def);
      }
    } else if (IsString(type)) {
      return "string";
    } else if (IsVector(type)) {
      return "[]" + NativeType(type.VectorType());
    } else if (type.base_type == BASE_TYPE_STRUCT) {
      return "*" + WrapInNameSpaceAndTrack(type.struct_def,
                                           NativeName(*type.struct_def));
    } else if (type.base_type == BASE_TYPE_UNION) {
      return "*" +
             WrapInNameSpaceAndTrack(type.enum_def, NativeName(*type.enum_def));
    }
    FLATBUFFERS_ASSERT(0);
    return std::string();
  }

  // Create a struct with a builder and the struct's arguments.
  void GenStructBuilder(const StructDef& struct_def, std::string* code_ptr) {
    BeginBuilderArgs(struct_def, code_ptr);
    StructBuilderArgs(struct_def, "", code_ptr);
    EndBuilderArgs(code_ptr);

    StructBuilderBody(struct_def, "", namer_.Type(struct_def), code_ptr);
    EndBuilderBody(code_ptr);
  }

  // Begin by declaring namespace and imports.
  void BeginFile(const std::string& name_space_name, const bool needs_imports,
                 const bool is_enum, std::string* code_ptr) {
    std::string& code = *code_ptr;
    code = code +
           "// Code generated by the FlatBuffers compiler. DO NOT EDIT.\n\n";
    code += "package " + name_space_name + "\n\n";

    // The imports are written in the three groups gci's
    // `standard, default, prefix(<module>)` layout wants, each sorted by
    // import path and separated by one blank line: the standard library; then
    // every other package (the flatbuffers runtime, and the bare namespace
    // paths used when there is no --go-module-name); then the packages under
    // --go-module-name. A pair holds (path, import line).
    typedef std::pair<std::string, std::string> Import;
    std::vector<Import> standard;
    std::vector<Import> other;
    std::vector<Import> local;
    const auto add = [&](const std::string& alias, const std::string& path) {
      const std::string line =
          (alias.empty() ? "" : alias + " ") + "\"" + path + "\"";
      if (IsStandardImport(path)) {
        standard.push_back(Import(path, line));
      } else if (IsModuleLocalImport(path)) {
        local.push_back(Import(path, line));
      } else {
        other.push_back(Import(path, line));
      }
    };

    if (needs_bytes_import_) add("", "bytes");
    if (needs_fmt_import_) add("", "fmt");
    // math is needed to support non-finite scalar default values.
    if (needs_math_import_) add("", "math");
    if (needs_slices_import_) add("", "slices");
    // sort is needed for deterministic map/set Pack() serialization.
    if (needs_sort_import_) add("", "sort");
    if (is_enum) add("", "strconv");
    if (needs_imports) {
      add("flatbuffers", parser_.opts.go_import.empty()
                             ? "github.com/google/flatbuffers/go"
                             : parser_.opts.go_import);
      for (auto it = tracked_imported_namespaces_.begin();
           it != tracked_imported_namespaces_.end(); ++it) {
        if ((*it)->defined_namespace->components.empty()) {
          add((*it)->name, (*it)->name);
        } else {
          add(NamespaceImportName((*it)->defined_namespace),
              NamespaceImportPath((*it)->defined_namespace));
        }
      }
    }

    const size_t count = standard.size() + other.size() + local.size();
    if (count == 0) return;
    if (count == 1) {
      const std::vector<Import>& only =
          !standard.empty() ? standard : (!other.empty() ? other : local);
      code += "import " + only.front().second + "\n\n";
      return;
    }
    code += "import (\n";
    bool first_group = true;
    for (std::vector<Import>* group : { &standard, &other, &local }) {
      if (group->empty()) continue;
      std::sort(group->begin(), group->end());
      if (!first_group) code += "\n";
      first_group = false;
      for (const Import& import : *group) code += "\t" + import.second + "\n";
    }
    code += ")\n\n";
  }

  // An import path of the Go standard library: its first element has no dot,
  // and it is not a namespace package. The generated code imports only these
  // standard packages.
  static bool IsStandardImport(const std::string& path) {
    static const char* const kStandard[] = { "bytes",  "fmt",  "math",
                                             "slices", "sort", "strconv" };
    for (const char* name : kStandard) {
      if (path == name) return true;
    }
    return false;
  }

  // An import path inside --go-module-name: the module itself or a package
  // under it. gci puts these in the `prefix(<module>)` group.
  bool IsModuleLocalImport(const std::string& path) const {
    const std::string& module = parser_.opts.go_module_name;
    if (module.empty()) return false;
    return path == module ||
           (path.size() > module.size() &&
            path.compare(0, module.size(), module) == 0 &&
            path[module.size()] == '/');
  }

  // Resets the needed imports before generating a new file.
  void ResetImports() {
    tracked_imported_namespaces_.clear();
    needs_bytes_import_ = false;
    needs_math_import_ = false;
    needs_sort_import_ = false;
    needs_fmt_import_ = false;
    needs_slices_import_ = false;
  }

  // Save out the generated code for a Go Table type.
  bool SaveType(const Definition& def, const std::string& classcode,
                const bool needs_imports, const bool is_enum) {
    if (!classcode.length()) return true;

    Namespace& ns = go_namespace_.components.empty() ? *def.defined_namespace
                                                     : go_namespace_;
    std::string code = "";
    BeginFile(ns.components.empty() ? def.name : LastNamespacePart(ns),
              needs_imports, is_enum, &code);
    code += classcode;
    // Strip extra newlines at end of file to make it gofmt-clean.
    while (code.length() > 2 && code.substr(code.length() - 2) == "\n\n") {
      code.pop_back();
    }
    std::string directory = namer_.Directories(ns);
    std::string file = namer_.File(def, SkipFile::Suffix);
    // Go ignores files starting with '_'. Strip leading underscores from
    // auto-generated entry table filenames (__Map_*, __Set_*).
    size_t start = 0;
    while (start < file.size() && file[start] == '_') ++start;
    if (start > 0) file = file.substr(start);
    EnsureDirExists(directory);
    std::string filename = directory + file;
    return parser_.opts.file_saver->SaveFile(filename.c_str(),
                                             GoLintLayout(code), false);
  }

  // Create the full name of the imported namespace (format: A__B__C).
  std::string NamespaceImportName(const Namespace* ns) const {
    return namer_.Namespace(*ns);
  }

  // Create the full path for the imported namespace (format: A/B/C).
  std::string NamespaceImportPath(const Namespace* ns) const {
    std::string path =
        namer_.Directories(*ns, SkipDir::OutputPathAndTrailingPathSeparator);
    if (!parser_.opts.go_module_name.empty()) {
      path = parser_.opts.go_module_name + "/" + path;
    }
    return path;
  }

  // Ensure that a type is prefixed with its go package import name if it is
  // used outside of its namespace.
  // Returns the correct verifier function call for a referenced table type.
  // Same namespace: "verify{Type}" (unexported, same file).
  // Cross namespace: "{Pkg}.Verify{Type}" (exported, different package).
  std::string VerifyFuncForTable(const StructDef* struct_def) {
    const std::string type_name = namer_.Type(*struct_def);
    if (CurrentNameSpace() == struct_def->defined_namespace) {
      return "verify" + type_name;
    }
    tracked_imported_namespaces_.insert(struct_def);
    std::string pkg;
    if (struct_def->defined_namespace->components.empty())
      pkg = struct_def->name;
    else
      pkg = NamespaceImportName(struct_def->defined_namespace);
    return pkg + ".Verify" + type_name;
  }

  std::string WrapInNameSpaceAndTrack(const Definition* def,
                                      const std::string& name) {
    if (CurrentNameSpace() == def->defined_namespace) return name;
    tracked_imported_namespaces_.insert(def);
    if (def->defined_namespace->components.empty())
      return def->name + "." + name;
    else
      return NamespaceImportName(def->defined_namespace) + "." + name;
  }

  const Namespace* CurrentNameSpace() const { return cur_name_space_; }

  static size_t MaxNameLength(const EnumDef& enum_def) {
    size_t max = 0;
    for (auto it = enum_def.Vals().begin(); it != enum_def.Vals().end(); ++it) {
      max = std::max((*it)->name.length(), max);
    }
    return max;
  }
};
}  // namespace go

static bool GenerateGo(const Parser& parser, const std::string& path,
                       const std::string& file_name) {
  go::GoGenerator generator(parser, path, file_name, parser.opts.go_namespace);
  return generator.generate();
}

namespace {

class GoCodeGenerator : public CodeGenerator {
 public:
  Status GenerateCode(const Parser& parser, const std::string& path,
                      const std::string& filename) override {
    if (!GenerateGo(parser, path, filename)) {
      return Status::ERROR;
    }
    return Status::OK;
  }

  Status GenerateCode(const uint8_t*, int64_t, const CodeGenOptions&) override {
    return Status::NOT_IMPLEMENTED;
  }

  Status GenerateMakeRule(const Parser& parser, const std::string& path,
                          const std::string& filename,
                          std::string& output) override {
    (void)parser;
    (void)path;
    (void)filename;
    (void)output;
    return Status::NOT_IMPLEMENTED;
  }

  Status GenerateGrpcCode(const Parser& parser, const std::string& path,
                          const std::string& filename) override {
    if (!GenerateGoGRPC(parser, path, filename)) {
      return Status::ERROR;
    }
    return Status::OK;
  }

  Status GenerateRootFile(const Parser& parser,
                          const std::string& path) override {
    (void)parser;
    (void)path;
    return Status::NOT_IMPLEMENTED;
  }

  bool IsSchemaOnly() const override { return true; }

  bool SupportsBfbsGeneration() const override { return false; }

  bool SupportsRootFileGeneration() const override { return false; }

  IDLOptions::Language Language() const override { return IDLOptions::kGo; }

  std::string LanguageName() const override { return "Go"; }
};
}  // namespace

std::unique_ptr<CodeGenerator> NewGoCodeGenerator() {
  return std::unique_ptr<GoCodeGenerator>(new GoCodeGenerator());
}

}  // namespace flatbuffers
