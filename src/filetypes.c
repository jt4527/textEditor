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

char *JAVA_HL_extensions[] = { ".java", NULL };
char *JAVA_HL_keywords[] = {
    "abstract", "assert", "break", "case", "catch", "class", "const",
    "continue", "default", "do", "else", "enum", "extends", "final",
    "finally", "for", "goto", "if", "implements", "import", "instanceof",
    "interface", "native", "new", "package", "private", "protected", "public",
    "return", "static", "strictfp", "super", "switch", "synchronized", "this",
    "throw", "throws", "transient", "try", "volatile", "while", "var",
    "record", "sealed", "permits", "yield", "true", "false", "null",
    "boolean|", "byte|", "char|", "double|", "float|", "int|", "long|",
    "short|", "void|", "String|", "Object|", "Integer|", "List|", "Map|",
    NULL
};

char *CS_HL_extensions[] = { ".cs", NULL };
char *CS_HL_keywords[] = {
    "abstract", "as", "base", "break", "case", "catch", "checked", "class",
    "const", "continue", "default", "delegate", "do", "else", "enum", "event",
    "explicit", "extern", "finally", "fixed", "for", "foreach", "goto", "if",
    "implicit", "in", "interface", "internal", "is", "lock", "namespace",
    "new", "operator", "out", "override", "params", "private", "protected",
    "public", "readonly", "ref", "return", "sealed", "sizeof", "stackalloc",
    "static", "struct", "switch", "this", "throw", "try", "typeof",
    "unchecked", "unsafe", "using", "virtual", "volatile", "while", "async",
    "await", "var", "record", "get", "set", "init", "yield", "true", "false",
    "null", "bool|", "byte|", "char|", "decimal|", "double|", "float|",
    "int|", "long|", "object|", "sbyte|", "short|", "string|", "uint|",
    "ulong|", "ushort|", "void|", "dynamic|", NULL
};

char *KT_HL_extensions[] = { ".kt", ".kts", NULL };
char *KT_HL_keywords[] = {
    "as", "break", "class", "continue", "do", "else", "false", "for", "fun",
    "if", "in", "interface", "is", "null", "object", "package", "return",
    "super", "this", "throw", "true", "try", "typealias", "val", "var",
    "when", "while", "by", "catch", "constructor", "finally", "get", "import",
    "init", "set", "where", "abstract", "annotation", "companion", "const",
    "data", "enum", "final", "inline", "inner", "internal", "lateinit",
    "open", "operator", "out", "override", "private", "protected", "public",
    "sealed", "suspend", "vararg", "Int|", "Long|", "Short|", "Byte|",
    "Double|", "Float|", "Boolean|", "Char|", "String|", "Unit|", "Any|",
    "Nothing|", "List|", "Map|", "Set|", "Array|", NULL
};

char *SWIFT_HL_extensions[] = { ".swift", NULL };
char *SWIFT_HL_keywords[] = {
    "associatedtype", "class", "deinit", "enum", "extension", "fileprivate",
    "func", "import", "init", "inout", "internal", "let", "open", "operator",
    "private", "protocol", "public", "rethrows", "static", "struct",
    "subscript", "typealias", "var", "break", "case", "continue", "default",
    "defer", "do", "else", "fallthrough", "for", "guard", "if", "in",
    "repeat", "return", "switch", "where", "while", "as", "catch", "false",
    "is", "nil", "super", "self", "Self", "throw", "throws", "true", "try",
    "async", "await", "some", "any", "Int|", "Double|", "Float|", "Bool|",
    "String|", "Character|", "Array|", "Dictionary|", "Set|", "Optional|",
    "Void|", NULL
};

char *PHP_HL_extensions[] = { ".php", NULL };
char *PHP_HL_keywords[] = {
    "abstract", "and", "array", "as", "break", "callable", "case", "catch",
    "class", "clone", "const", "continue", "declare", "default", "do", "echo",
    "else", "elseif", "empty", "endfor", "endforeach", "endif", "endswitch",
    "endwhile", "extends", "final", "finally", "fn", "for", "foreach",
    "function", "global", "goto", "if", "implements", "include",
    "include_once", "instanceof", "interface", "isset", "list", "match",
    "namespace", "new", "or", "print", "private", "protected", "public",
    "readonly", "require", "require_once", "return", "static", "switch",
    "throw", "trait", "try", "unset", "use", "var", "while", "xor", "yield",
    "true", "false", "null", "int|", "float|", "bool|", "string|", "void|",
    "mixed|", "object|", "iterable|", NULL
};

char *SQL_HL_extensions[] = { ".sql", NULL };
char *SQL_HL_keywords[] = {
    "select", "from", "where", "insert", "into", "values", "update", "set",
    "delete", "create", "table", "drop", "alter", "add", "index", "view",
    "join", "inner", "left", "right", "outer", "full", "on", "as", "and",
    "or", "not", "null", "is", "in", "exists", "between", "like", "group",
    "by", "order", "having", "limit", "offset", "union", "all", "distinct",
    "case", "when", "then", "else", "end", "primary", "key", "foreign",
    "references", "default", "unique", "check", "constraint", "begin",
    "commit", "rollback", "transaction", "with", "returning", "if", "int|",
    "integer|", "bigint|", "smallint|", "varchar|", "char|", "text|",
    "boolean|", "date|", "timestamp|", "numeric|", "decimal|", "real|",
    "float|", "serial|", "blob|", NULL
};

char *YAML_HL_extensions[] = { ".yml", ".yaml", NULL };
char *YAML_HL_keywords[] = {
    "true", "false", "null", "yes", "no", NULL
};

char *TOML_HL_extensions[] = { ".toml", NULL };
char *TOML_HL_keywords[] = {
    "true", "false", NULL
};

char *DOCKER_HL_extensions[] = { "Dockerfile", "Containerfile", ".dockerfile", NULL };
char *DOCKER_HL_keywords[] = {
    "FROM", "RUN", "CMD", "LABEL", "EXPOSE", "ENV", "ADD", "COPY",
    "ENTRYPOINT", "VOLUME", "USER", "WORKDIR", "ARG", "ONBUILD", "STOPSIGNAL",
    "HEALTHCHECK", "SHELL", "AS", NULL
};

char *PERL_HL_extensions[] = { ".pl", ".pm", NULL };
char *PERL_HL_keywords[] = {
    "my", "our", "local", "sub", "package", "use", "require", "if", "elsif",
    "else", "unless", "while", "until", "for", "foreach", "last", "next",
    "redo", "return", "do", "eval", "die", "warn", "print", "printf", "say",
    "and", "or", "not", "eq", "ne", "lt", "gt", "le", "ge", "cmp", "undef",
    "defined", "ref", "bless", "qw", NULL
};

char *R_HL_extensions[] = { ".r", ".R", NULL };
char *R_HL_keywords[] = {
    "function", "if", "else", "repeat", "while", "for", "in", "next", "break",
    "return", "TRUE", "FALSE", "NULL", "NA", "Inf", "NaN", "library",
    "require", NULL
};

char *ZIG_HL_extensions[] = { ".zig", NULL };
char *ZIG_HL_keywords[] = {
    "const", "var", "fn", "pub", "return", "if", "else", "while", "for",
    "break", "continue", "switch", "defer", "errdefer", "try", "catch",
    "orelse", "unreachable", "struct", "enum", "union", "error", "test",
    "comptime", "inline", "extern", "export", "packed", "align", "and", "or",
    "null", "undefined", "true", "false", "usingnamespace", "async", "await",
    "suspend", "resume", "u8|", "u16|", "u32|", "u64|", "usize|", "i8|",
    "i16|", "i32|", "i64|", "isize|", "f32|", "f64|", "bool|", "void|",
    "anytype|", "type|", "noreturn|", NULL
};

char *HS_HL_extensions[] = { ".hs", NULL };
char *HS_HL_keywords[] = {
    "module", "import", "qualified", "as", "hiding", "where", "let", "in",
    "case", "of", "if", "then", "else", "data", "type", "newtype", "class",
    "instance", "deriving", "do", "forall", "infixl", "infixr", "infix",
    "Int|", "Integer|", "Double|", "Float|", "Bool|", "Char|", "String|",
    "Maybe|", "Either|", "IO|", NULL
};

char *SCALA_HL_extensions[] = { ".scala", ".sc", NULL };
char *SCALA_HL_keywords[] = {
    "abstract", "case", "catch", "class", "def", "do", "else", "extends",
    "false", "final", "finally", "for", "if", "implicit", "import", "lazy",
    "match", "new", "null", "object", "override", "package", "private",
    "protected", "return", "sealed", "super", "this", "throw", "trait", "try",
    "true", "type", "val", "var", "while", "with", "yield", "given", "using",
    "enum", "then", "export", "Int|", "Long|", "Double|", "Float|",
    "Boolean|", "Char|", "String|", "Unit|", "Any|", "Option|", "List|",
    "Map|", NULL
};

char *DART_HL_extensions[] = { ".dart", NULL };
char *DART_HL_keywords[] = {
    "abstract", "as", "assert", "async", "await", "break", "case", "catch",
    "class", "const", "continue", "covariant", "default", "deferred", "do",
    "dynamic", "else", "enum", "export", "extends", "extension", "external",
    "factory", "false", "final", "finally", "for", "get", "hide", "if",
    "implements", "import", "in", "interface", "is", "late", "library",
    "mixin", "new", "null", "on", "operator", "part", "required", "rethrow",
    "return", "set", "show", "static", "super", "switch", "sync", "this",
    "throw", "true", "try", "typedef", "var", "while", "with", "yield",
    "int|", "double|", "num|", "bool|", "String|", "List|", "Map|", "Set|",
    "Future|", "Stream|", "void|", NULL
};

char *EX_HL_extensions[] = { ".ex", ".exs", NULL };
char *EX_HL_keywords[] = {
    "def", "defp", "defmodule", "defmacro", "defstruct", "defprotocol",
    "defimpl", "do", "end", "fn", "if", "else", "unless", "case", "cond",
    "when", "with", "for", "receive", "try", "catch", "rescue", "after",
    "raise", "import", "alias", "require", "use", "quote", "unquote", "true",
    "false", "nil", "and", "or", "not", "in", NULL
};

char *COBOL_HL_extensions[] = {
    ".cob", ".cbl", ".cpy", ".COB", ".CBL", ".CPY", NULL
};
/* COBOL ignores case and writes most keywords in capitals; "-" joins
   words (WORKING-STORAGE, END-IF), so these are matched whole. */
char *COBOL_HL_keywords[] = {
    "IDENTIFICATION", "ENVIRONMENT", "DATA", "PROCEDURE", "DIVISION",
    "SECTION", "PROGRAM-ID", "AUTHOR", "INSTALLATION", "DATE-WRITTEN",
    "CONFIGURATION", "SOURCE-COMPUTER", "OBJECT-COMPUTER", "SPECIAL-NAMES",
    "INPUT-OUTPUT", "FILE-CONTROL", "I-O-CONTROL", "FILE", "WORKING-STORAGE",
    "LOCAL-STORAGE", "LINKAGE", "SCREEN", "FD", "SD", "SELECT", "ASSIGN",
    "ORGANIZATION", "ACCESS", "MODE", "IS", "SEQUENTIAL", "RANDOM", "DYNAMIC",
    "INDEXED", "RELATIVE", "RECORD", "KEY", "STATUS", "MOVE", "ADD",
    "SUBTRACT", "MULTIPLY", "DIVIDE", "COMPUTE", "GIVING", "REMAINDER",
    "ROUNDED", "INTO", "BY", "FROM", "TO", "IF", "THEN", "ELSE", "END-IF",
    "EVALUATE", "WHEN", "OTHER", "END-EVALUATE", "PERFORM", "UNTIL",
    "VARYING", "TIMES", "THRU", "THROUGH", "TEST", "BEFORE", "AFTER",
    "END-PERFORM", "GO", "GOBACK", "STOP", "RUN", "EXIT", "CALL", "USING",
    "RETURNING", "END-CALL", "DISPLAY", "ACCEPT", "UPON", "OPEN", "CLOSE",
    "READ", "WRITE", "REWRITE", "DELETE", "START", "END-READ", "END-WRITE",
    "END-REWRITE", "END-DELETE", "END-START", "AT", "END", "NOT", "INVALID",
    "ON", "ERROR", "EXCEPTION", "OVERFLOW", "INITIALIZE", "STRING",
    "UNSTRING", "DELIMITED", "SIZE", "END-STRING", "END-UNSTRING", "INSPECT",
    "TALLYING", "REPLACING", "CONVERTING", "ALL", "LEADING", "FIRST",
    "CHARACTERS", "SET", "UP", "DOWN", "TRUE", "FALSE", "SEARCH",
    "END-SEARCH", "CONTINUE", "AND", "OR", "EQUAL", "EQUALS", "GREATER",
    "LESS", "THAN", "ZERO", "ZEROS", "ZEROES", "SPACE", "SPACES",
    "HIGH-VALUE", "HIGH-VALUES", "LOW-VALUE", "LOW-VALUES", "QUOTE", "QUOTES",
    "NULL", "NULLS", "COPY", "REPLACE", "OCCURS", "DEPENDING", "REDEFINES",
    "RENAMES", "VALUE", "VALUES", "FILLER", "ASCENDING", "DESCENDING", "SORT",
    "MERGE", "RELEASE", "RETURN", "WITH", "NO", "ADVANCING", "LINE", "LINES",
    "OF", "IN", "INPUT", "OUTPUT", "EXTEND", "I-O", "REEL", "UNIT",
    "FUNCTION", "ADDRESS", "LENGTH", "ENTRY", "NEXT", "SENTENCE", "ALSO",
    "ANY", "PIC|", "PICTURE|", "USAGE|", "COMP|", "COMP-1|", "COMP-2|",
    "COMP-3|", "COMP-4|", "COMP-5|", "COMPUTATIONAL|", "COMPUTATIONAL-3|",
    "BINARY|", "PACKED-DECIMAL|", "SIGN|", "SEPARATE|", "JUSTIFIED|", "JUST|",
    "BLANK|", "POINTER|", "INDEX|", "SYNC|", "SYNCHRONIZED|", NULL
};

/* The old languages. Forth words can be punctuation, and comments start
   with a word of their own: \ to the end of the line, ( ... ) inline. */
char *PAS_HL_extensions[] = { ".pas", ".pp", ".dpr", ".lpr", NULL };
char *PAS_HL_keywords[] = {
    "and", "array", "as", "asm", "begin", "case", "class", "const",
    "constructor", "destructor", "div", "do", "downto", "else", "end",
    "except", "exports", "file", "finalization", "finally", "for", "function",
    "goto", "if", "implementation", "in", "inherited", "initialization",
    "inline", "interface", "is", "label", "library", "mod", "nil", "not",
    "object", "of", "on", "operator", "or", "out", "packed", "procedure",
    "program", "property", "raise", "record", "repeat", "resourcestring",
    "set", "shl", "shr", "then", "threadvar", "to", "try", "type", "unit",
    "until", "uses", "var", "while", "with", "xor", "true", "false",
    "integer|", "cardinal|", "longint|", "shortint|", "smallint|", "byte|",
    "word|", "int64|", "real|", "double|", "single|", "extended|", "boolean|",
    "char|", "string|", "ansistring|", "widechar|", "pointer|", NULL
};

char *ADA_HL_extensions[] = { ".adb", ".ads", ".ada", NULL };
char *ADA_HL_keywords[] = {
    "abort", "abs", "abstract", "accept", "access", "aliased", "all", "and",
    "array", "at", "begin", "body", "case", "constant", "declare", "delay",
    "delta", "digits", "do", "else", "elsif", "end", "entry", "exception",
    "exit", "for", "function", "generic", "goto", "if", "in", "interface",
    "is", "limited", "loop", "mod", "new", "not", "null", "of", "or",
    "others", "out", "overriding", "package", "pragma", "private",
    "procedure", "protected", "raise", "range", "record", "rem", "renames",
    "requeue", "return", "reverse", "select", "separate", "some", "subtype",
    "synchronized", "tagged", "task", "terminate", "then", "type", "until",
    "use", "when", "while", "with", "xor", "true", "false", "Integer|",
    "Natural|", "Positive|", "Float|", "Long_Float|", "Boolean|",
    "Character|", "String|", "Duration|", NULL
};

char *LISP_HL_extensions[] = { ".lisp", ".lsp", ".cl", ".el", ".scm", ".ss", ".rkt", ".clj", ".cljs", ".cljc", ".edn", NULL };
char *LISP_HL_keywords[] = {
    "defun", "defmacro", "defvar", "defparameter", "defconstant", "defstruct",
    "defclass", "defmethod", "defgeneric", "define", "define-syntax",
    "define-record-type", "defn", "defn-", "def", "ns", "let", "let*",
    "letrec", "flet", "labels", "lambda", "fn", "if", "when", "unless",
    "cond", "case", "and", "or", "not", "progn", "prog1", "begin", "do",
    "dolist", "dotimes", "loop", "setq", "setf", "set!", "quote",
    "quasiquote", "unquote", "function", "apply", "funcall", "mapcar", "map",
    "filter", "reduce", "car", "cdr", "cons", "list", "append", "nil", "t",
    "else", "values", "handler-case", "unwind-protect", "require", "provide",
    "import", "in-package", "#t|", "#f|", "true|", "false|", NULL
};

char *BAS_HL_extensions[] = { ".bas", ".bi", ".vb", ".vbs", ".frm", NULL };
char *BAS_HL_keywords[] = {
    "and", "as", "by", "call", "case", "cls", "const", "data", "declare",
    "def", "dim", "do", "else", "elseif", "end", "exit", "for", "function",
    "gosub", "goto", "if", "input", "let", "line", "loop", "mod", "next",
    "not", "on", "open", "or", "print", "randomize", "read", "redim",
    "restore", "return", "select", "shared", "step", "stop", "sub", "then",
    "to", "type", "until", "wend", "while", "with", "xor", "true", "false",
    "sleep", "locate", "color", "screen", "width", "close", "get", "put",
    "write", "public", "private", "static", "byval", "byref", "option",
    "explicit", "set", "new", "nothing", "me", "class", "property", "imports",
    "module", "integer|", "long|", "single|", "double|", "string|",
    "boolean|", "byte|", "variant|", "object|", "date|", "currency|",
    "short|", NULL
};

char *FORTH_HL_extensions[] = { ".fs", ".fth", ".4th", ".forth", NULL };
char *FORTH_HL_keywords[] = {
    ":", ";", "if", "else", "then", "begin", "until", "while", "repeat",
    "again", "do", "?do", "loop", "+loop", "leave", "i", "j", "exit",
    "recurse", "variable", "constant", "value", "to", "create", "does>",
    "allot", "cells", "cell+", "here", ",", "c,", "@", "!", "c@", "c!", "+!",
    "dup", "?dup", "drop", "swap", "over", "rot", "-rot", "nip", "tuck",
    "pick", "roll", "2dup", "2drop", "2swap", "2over", ".", ".s", ".r", "u.",
    "cr", "emit", "space", "spaces", "type", "key", "accept", "immediate",
    "postpone", "[", "]", "[']", "'", "execute", "literal", "and", "or",
    "xor", "invert", "negate", "abs", "min", "max", "mod", "/mod", "*/", "=",
    "<", ">", "<>", "0=", "0<", "0>", "+", "-", "*", "/", "1+", "1-", "2*",
    "2/", "true|", "false|", NULL
};

char *ASM_HL_extensions[] = { ".asm", ".nasm", NULL };
char *ASM_HL_keywords[] = {
    "mov", "movzx", "movsx", "movq", "movl", "movw", "movb", "lea", "push",
    "pop", "call", "ret", "jmp", "je", "jne", "jz", "jnz", "jg", "jge", "jl",
    "jle", "ja", "jae", "jb", "jbe", "jc", "jnc", "js", "jns", "cmp", "test",
    "and", "or", "xor", "not", "neg", "inc", "dec", "add", "sub", "imul",
    "mul", "idiv", "div", "shl", "shr", "sal", "sar", "rol", "ror", "nop",
    "int", "syscall", "hlt", "leave", "enter", "cld", "std", "rep", "repe",
    "repne", "movsb", "movsd", "stosb", "stosd", "lodsb", "loop", "cmove",
    "cmovne", "sete", "setne", "cpuid", "cqo", "cdq", "cbw", "xchg", "bt",
    "bts", "btr", "ldr", "str", "ldp", "stp", "ldrb", "strb", "adr", "adrp",
    "b", "bl", "blr", "br", "bx", "cbz", "cbnz", "tbz", "tbnz", "svc", "mrs",
    "msr", "subs", "adds", "cmn", "csel", "cset", "madd", "msub", "udiv",
    "sdiv", "lsl", "lsr", "asr", "orr", "eor", "mvn", "movk", "movz", "beq",
    "bne", "bgt", "blt", "bge", "ble", "bhi", "blo", "section", "segment",
    "global", "extern", "bits", "org", "db", "dw", "dd", "dq", "dt", "resb",
    "resw", "resd", "resq", "times", "equ", "incbin", "define", "macro",
    "endmacro", "include", "proc", "endp", "rax|", "rbx|", "rcx|", "rdx|",
    "rsi|", "rdi|", "rbp|", "rsp|", "rip|", "eax|", "ebx|", "ecx|", "edx|",
    "esi|", "edi|", "ebp|", "esp|", "eip|", "ax|", "cx|", "dx|", "si|", "di|",
    "bp|", "sp|", "al|", "ah|", "bh|", "cl|", "ch|", "dl|", "dh|", "cs|",
    "ds|", "es|", "fs|", "gs|", "ss|", "r0|", "r1|", "r2|", "r3|", "r4|",
    "r5|", "r6|", "r7|", "r8|", "r9|", "r10|", "r11|", "r12|", "r13|", "r14|",
    "r15|", "x0|", "x1|", "x2|", "x3|", "x4|", "x5|", "x6|", "x7|", "x8|",
    "x9|", "x10|", "x11|", "x12|", "x13|", "x14|", "x15|", "x16|", "x17|",
    "x18|", "x19|", "x20|", "x21|", "x22|", "x23|", "x24|", "x25|", "x26|",
    "x27|", "x28|", "x29|", "x30|", "w0|", "w1|", "w2|", "w3|", "w4|", "w5|",
    "w6|", "w7|", "w8|", "w9|", "w10|", "w11|", "w12|", "w13|", "w14|",
    "w15|", "w16|", "w17|", "w18|", "w19|", "w20|", "w21|", "w22|", "w23|",
    "w24|", "w25|", "w26|", "w27|", "w28|", "w29|", "w30|", "lr|", "pc|",
    "xzr|", "wzr|", NULL
};

char *GAS_HL_extensions[] = { ".s", ".S", NULL };
char *GAS_HL_keywords[] = {
    "mov", "movzx", "movsx", "movq", "movl", "movw", "movb", "lea", "push",
    "pop", "call", "ret", "jmp", "je", "jne", "jz", "jnz", "jg", "jge", "jl",
    "jle", "ja", "jae", "jb", "jbe", "jc", "jnc", "js", "jns", "cmp", "test",
    "and", "or", "xor", "not", "neg", "inc", "dec", "add", "sub", "imul",
    "mul", "idiv", "div", "shl", "shr", "sal", "sar", "rol", "ror", "nop",
    "int", "syscall", "hlt", "leave", "enter", "cld", "std", "rep", "repe",
    "repne", "movsb", "movsd", "stosb", "stosd", "lodsb", "loop", "cmove",
    "cmovne", "sete", "setne", "cpuid", "cqo", "cdq", "cbw", "xchg", "bt",
    "bts", "btr", "ldr", "str", "ldp", "stp", "ldrb", "strb", "adr", "adrp",
    "b", "bl", "blr", "br", "bx", "cbz", "cbnz", "tbz", "tbnz", "svc", "mrs",
    "msr", "subs", "adds", "cmn", "csel", "cset", "madd", "msub", "udiv",
    "sdiv", "lsl", "lsr", "asr", "orr", "eor", "mvn", "movk", "movz", "beq",
    "bne", "bgt", "blt", "bge", "ble", "bhi", "blo", "text", "data", "bss",
    "globl", "global", "section", "byte", "word", "long", "quad", "ascii",
    "asciz", "string", "align", "type", "size", "file", "ident", "rax|",
    "rbx|", "rcx|", "rdx|", "rsi|", "rdi|", "rbp|", "rsp|", "rip|", "eax|",
    "ebx|", "ecx|", "edx|", "esi|", "edi|", "ebp|", "esp|", "eip|", "ax|",
    "cx|", "dx|", "si|", "di|", "bp|", "sp|", "al|", "ah|", "bh|", "cl|",
    "ch|", "dl|", "dh|", "cs|", "ds|", "es|", "fs|", "gs|", "ss|", "r0|",
    "r1|", "r2|", "r3|", "r4|", "r5|", "r6|", "r7|", "r8|", "r9|", "r10|",
    "r11|", "r12|", "r13|", "r14|", "r15|", "x0|", "x1|", "x2|", "x3|", "x4|",
    "x5|", "x6|", "x7|", "x8|", "x9|", "x10|", "x11|", "x12|", "x13|", "x14|",
    "x15|", "x16|", "x17|", "x18|", "x19|", "x20|", "x21|", "x22|", "x23|",
    "x24|", "x25|", "x26|", "x27|", "x28|", "x29|", "x30|", "w0|", "w1|",
    "w2|", "w3|", "w4|", "w5|", "w6|", "w7|", "w8|", "w9|", "w10|", "w11|",
    "w12|", "w13|", "w14|", "w15|", "w16|", "w17|", "w18|", "w19|", "w20|",
    "w21|", "w22|", "w23|", "w24|", "w25|", "w26|", "w27|", "w28|", "w29|",
    "w30|", "lr|", "pc|", "xzr|", "wzr|", NULL
};

struct editorSyntax HLDB[] = {
    {"c", C_HL_extensions, C_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"python", PY_HL_extensions, PY_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"javascript", JS_HL_extensions, JS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_BACKTICK_STRINGS, NULL, NULL, NULL},
    {"typescript", TS_HL_extensions, JS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_BACKTICK_STRINGS, NULL, NULL, NULL},
    {"rust", RS_HL_extensions, RS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_CHAR_LITERALS, NULL, NULL, NULL},
    {"go", GO_HL_extensions, GO_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_BACKTICK_RAW, NULL, NULL, NULL},
    {"shell", SH_HL_extensions, SH_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"json", JSON_HL_extensions, JSON_HL_keywords, "", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"markdown", MD_HL_extensions, MD_HL_keywords, "", "<!--", "-->", 0, NULL, NULL, NULL},
    {"html", HTML_HL_extensions, HTML_HL_keywords, "", "<!--", "-->", 0, NULL, NULL, NULL},
    {"css", CSS_HL_extensions, CSS_HL_keywords, "", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"lua", LUA_HL_extensions, LUA_HL_keywords, "--", "--[[", "]]",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"ruby", RB_HL_extensions, RB_HL_keywords, "#", "=begin", "=end",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"make", MK_HL_extensions, MK_HL_keywords, "#", "", "", 0, NULL, NULL, NULL},
    {"fortran", F_HL_extensions, F_HL_keywords, "!", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"java", JAVA_HL_extensions, JAVA_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"csharp", CS_HL_extensions, CS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"kotlin", KT_HL_extensions, KT_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"swift", SWIFT_HL_extensions, SWIFT_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"php", PHP_HL_extensions, PHP_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"sql", SQL_HL_extensions, SQL_HL_keywords, "--", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_KEYWORDS_NOCASE, NULL, NULL, NULL},
    {"yaml", YAML_HL_extensions, YAML_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"toml", TOML_HL_extensions, TOML_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"dockerfile", DOCKER_HL_extensions, DOCKER_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"perl", PERL_HL_extensions, PERL_HL_keywords, "#", "=pod", "=cut",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"r", R_HL_extensions, R_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS, NULL, NULL, NULL},
    {"zig", ZIG_HL_extensions, ZIG_HL_keywords, "//", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_CHAR_LITERALS, NULL, NULL, NULL},
    {"haskell", HS_HL_extensions, HS_HL_keywords, "--", "{-", "-}",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_CHAR_LITERALS, NULL, NULL, NULL},
    {"scala", SCALA_HL_extensions, SCALA_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"dart", DART_HL_extensions, DART_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"elixir", EX_HL_extensions, EX_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS |
     HL_TRIPLE_QUOTES, NULL, NULL, NULL},
    {"cobol", COBOL_HL_extensions, COBOL_HL_keywords, "*>", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_KEYWORDS_NOCASE |
     HL_HYPHEN_WORDS | HL_FIXED_FORM_COMMENTS |
     HL_NO_ESCAPES, NULL, NULL, NULL},
    {"pascal", PAS_HL_extensions, PAS_HL_keywords, "//", "{", "}",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_KEYWORDS_NOCASE |
     HL_NO_DQ_STRINGS | HL_NO_ESCAPES,
     NULL, "(*", "*)"},
    {"ada", ADA_HL_extensions, ADA_HL_keywords, "--", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS |
     HL_KEYWORDS_NOCASE | HL_NO_ESCAPES,
     NULL, NULL, NULL},
    {"lisp", LISP_HL_extensions, LISP_HL_keywords, ";", "#|", "|#",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_HYPHEN_WORDS |
     HL_NO_SQ_STRINGS,
     NULL, NULL, NULL},
    {"basic", BAS_HL_extensions, BAS_HL_keywords, "'", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_KEYWORDS_NOCASE |
     HL_NO_SQ_STRINGS | HL_NO_ESCAPES,
     "REM", NULL, NULL},
    {"forth", FORTH_HL_extensions, FORTH_HL_keywords, "\\", "(", ")",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_KEYWORDS_NOCASE |
     HL_SPACE_WORDS | HL_NO_SQ_STRINGS | HL_NO_ESCAPES,
     NULL, NULL, NULL},
    {"asm", ASM_HL_extensions, ASM_HL_keywords, ";", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_KEYWORDS_NOCASE |
     HL_NO_ESCAPES,
     NULL, NULL, NULL},
    {"gas", GAS_HL_extensions, GAS_HL_keywords, "# ", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_KEYWORDS_NOCASE,
     "//", NULL, NULL}
};

const unsigned int HLDB_ENTRIES = sizeof(HLDB) / sizeof(HLDB[0]);
