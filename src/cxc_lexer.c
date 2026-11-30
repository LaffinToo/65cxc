#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "cxc_lexer.h"

void cxc_lexer_init(CxCLexer *lexer, const char *source) {
    lexer->source = source;
    lexer->cursor = source;
    lexer->line   = 1;
    lexer->col    = 1;

    /* Skip UTF-8 BOM if present */
    if ((unsigned char)source[0] == 0xEF &&
        (unsigned char)source[1] == 0xBB &&
        (unsigned char)source[2] == 0xBF) {
        lexer->cursor += 3;
    }
}

static char peek(CxCLexer *lexer) {
    return *lexer->cursor;
}

static char peek_next(CxCLexer *lexer) {
    if (*lexer->cursor == '\0') return '\0';
    return *(lexer->cursor + 1);
}

static char advance(CxCLexer *lexer) {
    char c = *lexer->cursor++;
    if (c == '\n') {
        lexer->line++;
        lexer->col = 1;
    } else {
        lexer->col++;
    }
    return c;
}

static bool match(CxCLexer *lexer, char expected) {
    if (*lexer->cursor != expected) return false;
    advance(lexer);
    return true;
}

static void skip_whitespace_and_comments(CxCLexer *lexer) {
    while (*lexer->cursor) {
        char c = peek(lexer);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance(lexer);
        } else if (c == '/' && peek_next(lexer) == '/') {
            /* Line comment */
            while (peek(lexer) && peek(lexer) != '\n') advance(lexer);
        } else if (c == '/' && peek_next(lexer) == '*') {
            /* Block comment */
            advance(lexer); advance(lexer);
            while (peek(lexer) && !(peek(lexer) == '*' && peek_next(lexer) == '/')) {
                advance(lexer);
            }
            if (peek(lexer)) { advance(lexer); advance(lexer); }
        } else if (c == '#') {
            /* Script-style comment */
            while (peek(lexer) && peek(lexer) != '\n') advance(lexer);
        } else {
            break;
        }
    }
}

static CxCToken make_token(CxCLexer *lexer, CxCTokenType type, const char *start) {
    CxCToken tok;
    tok.type    = type;
    tok.start   = start;
    tok.length  = (size_t)(lexer->cursor - start);
    tok.line    = lexer->line;
    tok.col     = lexer->col - (int)tok.length;
    tok.int_val = 0;
    tok.str_val[0] = '\0';
    if (tok.length < sizeof(tok.str_val)) {
        memcpy(tok.str_val, start, tok.length);
        tok.str_val[tok.length] = '\0';
    }
    return tok;
}

static CxCToken make_int_token(CxCLexer *lexer, const char *start, int64_t val) {
    CxCToken tok = make_token(lexer, TOK_INT, start);
    tok.int_val = val;
    return tok;
}

static CxCTokenType check_keyword(const char *text, size_t len) {
    if (len == 6 && memcmp(text, "module", 6) == 0) return TOK_MODULE;
    if (len == 6 && memcmp(text, "packet", 6) == 0) return TOK_PACKET;
    if (len == 6 && memcmp(text, "export", 6) == 0) return TOK_EXPORT;
    if (len == 6 && memcmp(text, "import", 6) == 0) return TOK_IMPORT;
    if (len == 6 && memcmp(text, "extern", 6) == 0) return TOK_EXTERN;
    if (len == 6 && memcmp(text, "return", 6) == 0) return TOK_RETURN;
    if (len == 6 && memcmp(text, "repeat", 6) == 0) return TOK_REPEAT;
    if (len == 4 && memcmp(text, "step", 4) == 0) return TOK_STEP;
    if (len == 4 && memcmp(text, "func", 4) == 0) return TOK_FUNC;
    if (len == 5 && memcmp(text, "while", 5) == 0) return TOK_WHILE;
    if (len == 5 && memcmp(text, "yield", 5) == 0) return TOK_YIELD;
    if (len == 4 && memcmp(text, "halt", 4) == 0) return TOK_HALT;
    if (len == 2 && memcmp(text, "if", 2) == 0) return TOK_IF;
    if (len == 4 && memcmp(text, "else", 4) == 0) return TOK_ELSE;
    if (len == 2 && memcmp(text, "do", 2) == 0) return TOK_DO;
    if (len == 3 && memcmp(text, "for", 3) == 0) return TOK_FOR;
    if (len == 5 && memcmp(text, "break", 5) == 0) return TOK_BREAK;
    if (len == 8 && memcmp(text, "continue", 8) == 0) return TOK_CONTINUE;
    if (len == 5 && memcmp(text, "const", 5) == 0) return TOK_CONST;

    return TOK_IDENT;
}

CxCToken cxc_lexer_next(CxCLexer *lexer) {
    skip_whitespace_and_comments(lexer);

    const char *start = lexer->cursor;
    if (*start == '\0') {
        return make_token(lexer, TOK_EOF, start);
    }

    char c = advance(lexer);

    /* Identifiers & Keywords */
    if (isalpha((unsigned char)c) || c == '_') {
        while (isalnum((unsigned char)peek(lexer)) || peek(lexer) == '_') {
            advance(lexer);
        }
        size_t len = (size_t)(lexer->cursor - start);
        CxCTokenType type = check_keyword(start, len);
        return make_token(lexer, type, start);
    }

    /* Numbers: Decimal, Hex (0x... or $...), Binary (0b...) */
    if (c == '$' && isxdigit((unsigned char)peek(lexer))) {
        int64_t val = 0;
        while (isxdigit((unsigned char)peek(lexer))) {
            char hc = advance(lexer);
            val = (val << 4) | (isdigit((unsigned char)hc) ? (hc - '0') : (tolower((unsigned char)hc) - 'a' + 10));
        }
        return make_int_token(lexer, start, val);
    }

    if (isdigit((unsigned char)c)) {
        int64_t val = 0;
        if (c == '0' && (peek(lexer) == 'x' || peek(lexer) == 'X')) {
            advance(lexer); /* 'x' */
            while (isxdigit((unsigned char)peek(lexer))) {
                char hc = advance(lexer);
                val = (val << 4) | (isdigit((unsigned char)hc) ? (hc - '0') : (tolower((unsigned char)hc) - 'a' + 10));
            }
        } else if (c == '0' && (peek(lexer) == 'b' || peek(lexer) == 'B')) {
            advance(lexer); /* 'b' */
            while (peek(lexer) == '0' || peek(lexer) == '1') {
                val = (val << 1) | (advance(lexer) - '0');
            }
        } else {
            val = c - '0';
            while (isdigit((unsigned char)peek(lexer))) {
                val = val * 10 + (advance(lexer) - '0');
            }
        }
        return make_int_token(lexer, start, val);
    }

    /* String literals */
    if (c == '"' || c == '\'') {
        char quote = c;
        CxCToken tok = make_token(lexer, TOK_STRING, start);
        size_t idx = 0;
        while (peek(lexer) && peek(lexer) != quote) {
            char ch = advance(lexer);
            if (ch == '\\' && peek(lexer)) {
                char esc = advance(lexer);
                if (esc == 'n') ch = '\n';
                else if (esc == 't') ch = '\t';
                else if (esc == 'r') ch = '\r';
                else if (esc == '0') ch = '\0';
                else if (esc == '\\') ch = '\\';
                else if (esc == quote) ch = quote;
                else ch = esc;
            }
            if (idx < sizeof(tok.str_val) - 1) {
                tok.str_val[idx++] = ch;
            }
        }
        tok.str_val[idx] = '\0';
        if (peek(lexer) == quote) advance(lexer);
        tok.length = (size_t)(lexer->cursor - start);
        return tok;
    }

    /* Single and Multi-character Operators */
    switch (c) {
        case '+':
            if (match(lexer, '+')) return make_token(lexer, TOK_INC, start);
            if (match(lexer, '=')) return make_token(lexer, TOK_PLUS_ASSIGN, start);
            return make_token(lexer, TOK_PLUS, start);
        case '-':
            if (match(lexer, '-')) return make_token(lexer, TOK_DEC, start);
            if (match(lexer, '=')) return make_token(lexer, TOK_MINUS_ASSIGN, start);
            return make_token(lexer, TOK_MINUS, start);
        case '*': return make_token(lexer, match(lexer, '=') ? TOK_MUL_ASSIGN : TOK_STAR, start);
        case '/': return make_token(lexer, match(lexer, '=') ? TOK_DIV_ASSIGN : TOK_SLASH, start);
        case '%': return make_token(lexer, match(lexer, '=') ? TOK_MOD_ASSIGN : TOK_PERCENT, start);
        case '&':
            if (match(lexer, '&')) return make_token(lexer, TOK_AND, start);
            if (match(lexer, '=')) return make_token(lexer, TOK_AND_ASSIGN, start);
            return make_token(lexer, TOK_AMP, start);
        case '|':
            if (match(lexer, '|')) return make_token(lexer, TOK_OR, start);
            if (match(lexer, '=')) return make_token(lexer, TOK_OR_ASSIGN, start);
            return make_token(lexer, TOK_PIPE, start);
        case '^': return make_token(lexer, match(lexer, '=') ? TOK_XOR_ASSIGN : TOK_CARET, start);
        case '~': return make_token(lexer, TOK_TILDE, start);
        case '=': return make_token(lexer, match(lexer, '=') ? TOK_EQ : TOK_ASSIGN, start);
        case '!': return make_token(lexer, match(lexer, '=') ? TOK_NE : TOK_NOT, start);
        case '<':
            if (match(lexer, '<')) return make_token(lexer, match(lexer, '=') ? TOK_SHL_ASSIGN : TOK_LSHIFT, start);
            if (match(lexer, '=')) {
                if (match(lexer, '>')) return make_token(lexer, TOK_SWAP, start);
                return make_token(lexer, TOK_LE, start);
            }
            return make_token(lexer, TOK_LT, start);
        case '>':
            if (match(lexer, '>')) return make_token(lexer, match(lexer, '=') ? TOK_SHR_ASSIGN : TOK_RSHIFT, start);
            if (match(lexer, '=')) return make_token(lexer, TOK_GE, start);
            return make_token(lexer, TOK_GT, start);
        case '.': return make_token(lexer, TOK_DOT, start);
        case '{': return make_token(lexer, TOK_LBRACE, start);
        case '}': return make_token(lexer, TOK_RBRACE, start);
        case '(': return make_token(lexer, TOK_LPAREN, start);
        case ')': return make_token(lexer, TOK_RPAREN, start);
        case '[': return make_token(lexer, TOK_LBRACKET, start);
        case ']': return make_token(lexer, TOK_RBRACKET, start);
        case ',': return make_token(lexer, TOK_COMMA, start);
        case ':': return make_token(lexer, match(lexer, ':') ? TOK_COLON_COLON : TOK_COLON, start);
        case ';': return make_token(lexer, TOK_SEMICOLON, start);
        case '@': return make_token(lexer, TOK_AT, start);
    }

    return make_token(lexer, TOK_UNKNOWN, start);
}

const char *cxc_token_type_name(CxCTokenType type) {
    switch (type) {
        case TOK_EOF: return "EOF";
        case TOK_IDENT: return "IDENT";
        case TOK_INT: return "INT";
        case TOK_STRING: return "STRING";
        case TOK_MODULE: return "module";
        case TOK_PACKET: return "packet";
        case TOK_EXPORT: return "export";
        case TOK_IMPORT: return "import";
        case TOK_STEP: return "step";
        case TOK_FUNC: return "func";
        case TOK_EXTERN: return "extern";
        case TOK_IF: return "if";
        case TOK_ELSE: return "else";
        case TOK_WHILE: return "while";
        case TOK_DO: return "do";
        case TOK_FOR: return "for";
        case TOK_REPEAT: return "repeat";
        case TOK_BREAK: return "break";
        case TOK_CONTINUE: return "continue";
        case TOK_RETURN: return "return";
        case TOK_YIELD: return "yield";
        case TOK_HALT: return "halt";
        case TOK_CONST: return "const";
        case TOK_SWAP: return "<=>";
        case TOK_DOT: return ".";
        case TOK_AT: return "@";
        case TOK_COLON_COLON: return "::";
        default: return "TOKEN";
    }
}