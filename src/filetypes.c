/* filetypes.c -- Syntax highlighting database: one entry per language */

#include "kilo.h"

/*** filetypes ***/

char *C_HL_extensions[] = { ".c", ".h", ".cpp", ".cc", ".cxx", ".hpp", ".hh", NULL };
char *C_HL_keywords[] = {
    "switch", "if", "while", "for", "break", "continue", "return", "else",
    "struct", "union", "typedef", "static", "enum", "class", "case",

    "int|", "long|", "double|", "float|", "char|", "unsigned|", "signed|",
    "void|", NULL
};

char *PY_HL_extensions[] = { ".py", ".pyw", NULL };
char *PY_HL_keywords[] = {
    "def", "class", "if", "elif", "else", "for", "while", "break", "continue",
    "return", "import", "from", "as", "with", "try", "except", "finally",
    "raise", "pass", "lambda", "global", "nonlocal", "assert", "del", "in",
    "is", "not", "and", "or", "yield", "async", "await", "match", "case",
    "True", "False", "None",

    "int|", "float|", "str|", "bool|", "list|", "dict|", "set|", "tuple|",
    "bytes|", "object|", NULL
};

char *JS_HL_extensions[] = { ".js", ".jsx", ".mjs", ".cjs", NULL };
char *JS_HL_keywords[] = {
    "function", "return", "if", "else", "for", "while", "do", "break",
    "continue", "switch", "case", "default", "var", "let", "const", "class",
    "extends", "super", "new", "this", "typeof", "instanceof", "delete",
    "in", "of", "try", "catch", "finally", "throw", "async", "await",
    "yield", "import", "export", "from", "static", "null", "undefined",
    "true", "false",

    "number|", "string|", "boolean|", "object|", "symbol|", "bigint|",
    "any|", "unknown|", "never|", "void|", "enum|", "interface|", "type|",
    "namespace|", "declare|", "abstract|", "implements|", "readonly|",
    "public|", "private|", "protected|", NULL
};

char *TS_HL_extensions[] = { ".ts", ".tsx", NULL };

char *RS_HL_extensions[] = { ".rs", NULL };
char *RS_HL_keywords[] = {
    "fn", "let", "mut", "const", "static", "if", "else", "match", "while",
    "loop", "for", "in", "break", "continue", "return", "struct", "enum",
    "trait", "impl", "pub", "crate", "mod", "use", "as", "where", "unsafe",
    "async", "await", "move", "ref", "dyn", "true", "false", "self", "Self",
    "super", "extern",

    "i8|", "i16|", "i32|", "i64|", "i128|", "isize|", "u8|", "u16|", "u32|",
    "u64|", "u128|", "usize|", "f32|", "f64|", "bool|", "char|", "str|",
    "String|", "Vec|", "Option|", "Result|", "Box|", "Rc|", "Arc|",
    "RefCell|", "HashMap|", "HashSet|", NULL
};

char *GO_HL_extensions[] = { ".go", NULL };
char *GO_HL_keywords[] = {
    "package", "import", "func", "return", "if", "else", "for", "range",
    "switch", "case", "default", "break", "continue", "go", "defer",
    "select", "chan", "var", "const", "type", "struct", "interface", "map",
    "fallthrough", "goto", "nil", "true", "false",

    "int|", "int8|", "int16|", "int32|", "int64|", "uint|", "uint8|",
    "uint16|", "uint32|", "uint64|", "uintptr|", "float32|", "float64|",
    "complex64|", "complex128|", "byte|", "rune|", "string|", "bool|",
    "error|", "any|", NULL
};

char *SH_HL_extensions[] = { ".sh", ".bash", ".zsh", ".bashrc", ".profile", NULL };
char *SH_HL_keywords[] = {
    "if", "then", "else", "elif", "fi", "for", "while", "until", "do",
    "done", "case", "esac", "function", "return", "exit", "export", "local",
    "readonly", "declare", "unset", "shift", "source", "alias", "eval",
    "exec", "trap", "set",

    "echo|", "printf|", "read|", "cd|", "pushd|", "popd|", "jobs|", "fg|",
    "bg|", "wait|", "test|", "type|", "pwd|", "kill|", NULL
};

char *JSON_HL_extensions[] = { ".json", NULL };
char *JSON_HL_keywords[] = { "true", "false", "null", NULL };

char *MD_HL_extensions[] = { ".md", ".markdown", NULL };
char *MD_HL_keywords[] = { NULL };

char *HTML_HL_extensions[] = { ".html", ".htm", NULL };
char *HTML_HL_keywords[] = {
    "html", "head", "body", "title", "meta", "link", "script", "style",
    "div", "span", "p", "a", "img", "ul", "ol", "li", "table", "tr", "td",
    "th", "form", "input", "button", "select", "option", "textarea", "label",
    "h1", "h2", "h3", "h4", "h5", "h6", "header", "footer", "nav", "main",
    "section", "article", "aside", "br", "hr", "strong", "em", "small", NULL
};

char *CSS_HL_extensions[] = { ".css", NULL };
char *CSS_HL_keywords[] = {
    "color", "background-color", "border", "margin", "padding", "font-family",
    "font-size", "font-weight", "text-align", "display", "position", "top",
    "left", "right", "bottom", "width", "height", "float", "clear", "z-index",
    "overflow", "cursor", "opacity", "transition", "transform", NULL
};

char *LUA_HL_extensions[] = { ".lua", NULL };
char *LUA_HL_keywords[] = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
    "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return",
    "then", "true", "until", "while",
    "print|", "pairs|", "ipairs|", "type|", "tonumber|", "tostring|",
    "require|", "assert|", "error|", "select|", "next|", "string|",
    "table|", "math|", "io|", "os|", "setmetatable|", "getmetatable|", NULL
};

char *RB_HL_extensions[] = { ".rb", NULL };
char *RB_HL_keywords[] = {
    "def", "end", "if", "elsif", "else", "unless", "while", "until", "for",
    "do", "class", "module", "begin", "rescue", "ensure", "return", "yield",
    "true", "false", "nil", "self", "super", "and", "or", "not", "in", "then",
    "case", "when", "require", "require_relative", "include", "extend",
    "puts|", "print|", "p|", "gets|", "raise|", "lambda|", "proc|",
    "attr_accessor|", "attr_reader|", "attr_writer|", NULL
};

char *MK_HL_extensions[] = { ".mk", ".mak", "Makefile", "makefile", "GNUmakefile", NULL };
char *MK_HL_keywords[] = {
    "ifeq", "ifneq", "ifdef", "ifndef", "else", "endif", "include",
    "define", "endef", "export", "unexport", "override", "vpath", NULL
};

char *F_HL_extensions[] = {
    ".f", ".for", ".f77", ".f90", ".f95", ".f03", ".f08",
    ".F", ".FOR", ".F77", ".F90", ".F95", ".F03", ".F08", NULL
};
char *F_HL_keywords[] = {
    "program", "module", "end", "use", "only", "implicit", "none",
    "subroutine", "function", "contains", "interface", "procedure", "entry",
    "if", "then", "else", "elseif", "do", "while", "select", "case",
    "default", "where", "elsewhere", "forall",
    "return", "stop", "exit", "cycle", "call", "continue",
    "intrinsic", "external", "public", "private", "parameter", "allocatable",
    "pointer", "target", "optional", "intent", "inout", "dimension", "save",
    "data", "common", "equivalence", "namelist", "bind", "type", "class",
    "sequence", "result", "pure", "elemental", "recursive", "value",
    "volatile", "protected", "block", "abstract", "extends", "final",
    "generic", "operator", "assignment", "true", "false",
    /* intrinsic types (green) */
    "integer|", "real|", "complex|", "logical|", "character|", "double|",
    /* common intrinsics and I/O (green) */
    "print|", "write|", "read|", "open|", "close|", "format|", "allocate|",
    "deallocate|", "abs|", "sin|", "cos|", "tan|", "sqrt|", "exp|", "log|",
    "max|", "min|", "mod|", "int|", "dble|", "char|", "len|", "size|",
    "shape|", "sum|", "product|", "count|", "maxval|", "minval|",
    "dot_product|", "matmul|", "transpose|", "trim|", "adjustl|", "adjustr|",
    "len_trim|", "index|", "scan|", "verify|", "null|", "new_line|", NULL
};

struct editorSyntax HLDB[] = {
    {"c", C_HL_extensions, C_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"python", PY_HL_extensions, PY_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_TRIPLE_QUOTES},
    {"javascript", JS_HL_extensions, JS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_BACKTICK_STRINGS},
    {"typescript", TS_HL_extensions, JS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_BACKTICK_STRINGS},
    {"rust", RS_HL_extensions, RS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS},
    {"go", GO_HL_extensions, GO_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_BACKTICK_RAW},
    {"shell", SH_HL_extensions, SH_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"json", JSON_HL_extensions, JSON_HL_keywords, "", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"markdown", MD_HL_extensions, MD_HL_keywords, "", "<!--", "-->", 0},
    {"html", HTML_HL_extensions, HTML_HL_keywords, "", "<!--", "-->", 0},
    {"css", CSS_HL_extensions, CSS_HL_keywords, "", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"lua", LUA_HL_extensions, LUA_HL_keywords, "--", "--[[", "]]",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"ruby", RB_HL_extensions, RB_HL_keywords, "#", "=begin", "=end",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"make", MK_HL_extensions, MK_HL_keywords, "#", "", "", 0},
    {"fortran", F_HL_extensions, F_HL_keywords, "!", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS}
};

const unsigned int HLDB_ENTRIES = sizeof(HLDB) / sizeof(HLDB[0]);
