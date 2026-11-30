#ifndef CXC_LEXER_H
#define CXC_LEXER_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_INT,
    TOK_STRING,

    /* Keywords */
    TOK_MODULE,
    TOK_PACKET,
    TOK_EXPORT,
    TOK_IMPORT,
    TOK_STEP,
    TOK_FUNC,
    TOK_EXTERN,
    TOK_IF,
    TOK_ELSE,
    TOK_WHILE,
    TOK_DO,
    TOK_FOR,
    TOK_REPEAT,
    TOK_BREAK,
    TOK_CONTINUE,
    TOK_RETURN,
    TOK_YIELD,
    TOK_HALT,
    TOK_CONST,

    /* Operators */
    TOK_PLUS,         /* + */
    TOK_MINUS,        /* - */
    TOK_STAR,         /* * */
    TOK_SLASH,        /* / */
    TOK_PERCENT,      /* % */
    TOK_AMP,          /* & */
    TOK_PIPE,         /* | */
    TOK_CARET,        /* ^ */
    TOK_TILDE,        /* ~ */
    TOK_LSHIFT,       /* << */
    TOK_RSHIFT,       /* >> */
    TOK_ASSIGN,       /* = */
    TOK_PLUS_ASSIGN,  /* += */
    TOK_MINUS_ASSIGN, /* -= */
    TOK_MUL_ASSIGN,   /* *= */
    TOK_DIV_ASSIGN,   /* /= */
    TOK_MOD_ASSIGN,   /* %= */
    TOK_AND_ASSIGN,   /* &= */
    TOK_OR_ASSIGN,    /* |= */
    TOK_XOR_ASSIGN,   /* ^= */
    TOK_SHL_ASSIGN,   /* <<= */
    TOK_SHR_ASSIGN,   /* >>= */
    TOK_INC,          /* ++ */
    TOK_DEC,          /* -- */
    TOK_EQ,           /* == */
    TOK_NE,           /* != */
    TOK_LT,           /* < */
    TOK_LE,           /* <= */
    TOK_GT,           /* > */
    TOK_GE,           /* >= */
    TOK_AND,          /* && */
    TOK_OR,           /* || */
    TOK_NOT,          /* ! */
    TOK_SWAP,         /* <=> */
    TOK_DOT,          /* . */
    TOK_COLON,        /* : */
    TOK_COLON_COLON,  /* :: */

    /* Delimiters */
    TOK_LBRACE,       /* { */
    TOK_RBRACE,       /* } */
    TOK_LPAREN,       /* ( */
    TOK_RPAREN,       /* ) */
    TOK_LBRACKET,     /* [ */
    TOK_RBRACKET,     /* ] */
    TOK_COMMA,        /* , */
    TOK_SEMICOLON,    /* ; */
    TOK_AT,           /* @ */

    TOK_UNKNOWN
} CxCTokenType;

typedef struct {
    CxCTokenType type;
    const char  *start;
    size_t       length;
    int          line;
    int          col;
    int64_t      int_val;
    char         str_val[256];
} CxCToken;

typedef struct {
    const char *source;
    const char *cursor;
    int         line;
    int         col;
} CxCLexer;

void     cxc_lexer_init(CxCLexer *lexer, const char *source);
CxCToken cxc_lexer_next(CxCLexer *lexer);
const char *cxc_token_type_name(CxCTokenType type);

#endif /* CXC_LEXER_H */