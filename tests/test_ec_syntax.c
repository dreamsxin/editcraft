/* test_ec_syntax: the .stx reader and the lexer. A text is lexed line by
 * line into a picture of what colour every byte gets, and the picture is
 * compared with the one written in the test (they are printed one under the
 * other when they differ). */
#include "test_util.h"

#include "core/ec_syntax.h"
#include "core/ec_syntax_int.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A C-like syntax with every feature the lexer knows about. */
#define STX_C \
    "#TITLE=T\n" \
    "#QUOTATION1='\n" \
    "#QUOTATION2=\"\n" \
    "#CONTINUE_QUOTE=n\n" \
    "#LINECOMMENT=//\n" \
    "#COMMENTON=/*\n" \
    "#COMMENTOFF=*/\n" \
    "#NESTED_COMMENT=y\n" \
    "#ESCAPE=\\\n" \
    "#CASE=n\n" \
    "#NUMBER_PATTERN=cpp\n" \
    "#KEYWORD=Reserved\n" \
    "int\n" \
    "return\n" \
    "^;odd\n" \
    "#KEYWORD=Types\n" \
    "size_t\n"

#define STX_HTML \
    "#TITLE=HTML\n" \
    "#SPECIAL_STX=html\n" \
    "#DELIMITER=<>=/\"'\n" \
    "#KEYWORD=Tags\n" \
    "body\n" \
    "div\n" \
    "#KEYWORD=Attributes\n" \
    "class\n"

#define STX_PHP \
    "#TITLE=PHP\n" \
    "#HTML_EMBEDDED=y\n" \
    "#SCRIPT_BEGIN=<?\n" \
    "#SCRIPT_END=?>\n" \
    "#QUOTATION1='\n" \
    "#QUOTATION2=\"\n" \
    "#CONTINUE_QUOTE=y\n" \
    "#LINECOMMENT=//\n" \
    "#COMMENTON=/*\n" \
    "#COMMENTOFF=*/\n" \
    "#CASE=n\n" \
    "#KEYWORD=Words\n" \
    "if\n"

#define PARSE(s, text) ec_syntax_parse((s), (text), strlen(text), err, sizeof err)

static ec_syntax g_s, g_host;
static char g_pic[8192], g_plain[256];

static void load(const char *text) {
    char err[128] = "";
    ec_syntax_free(&g_s);
    ec_syntax_init(&g_s);
    if (!ec_syntax_parse(&g_s, text, strlen(text), err, sizeof err)) {
        printf("  the syntax did not load: %s\n", err);
        ec_test_failures++;
    }
}

/* all plain */
static const char *plain(const char *text) {
    size_t n = strlen(text);
    if (n > sizeof g_plain - 1) n = sizeof g_plain - 1;
    memset(g_plain, '.', n);
    g_plain[n] = '\0';
    return g_plain;
}

/* the tokens of the last picture, kept for the report of a mismatch */
static ec_token g_tok[256];
static size_t g_tokline[256], g_ntok;

static void record(const ec_token *tok, size_t k, size_t ln) {
    for (size_t i = 0; i < k && g_ntok < 256; i++, g_ntok++) {
        g_tok[g_ntok] = tok[i];
        g_tokline[g_ntok] = ln;
    }
}

/* '.' plain, 'c' comment, 's' string, 'n' number, '0'..'9' keyword group,
 * 'm' markup, 'p' package name, '|' line break. */
static const char *picture(const ec_syntax *host, const char *text) {
    ec_lexer lx;
    ec_lex_state st;
    ec_token tok[64];
    const char *p = text;
    size_t w = 0, ln = 0;
    lx.syn = &g_s;
    lx.host = host;
    st = ec_lex_start(&lx);
    g_ntok = 0;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p), k = 0;
        if (!ec_syntax_line(&lx, p, n, &st, tok, 64, &k)) printf("  (the token array was too small for a test line)\n");
        memset(g_pic + w, '.', n);
        for (size_t i = 0; i < k; i++) {
            char kind = (int)tok[i].kind < EC_SYNTAX_GROUPS ? (char)('0' + tok[i].kind) : tok[i].kind == EC_TOKEN_COMMENT ? 'c' : tok[i].kind == EC_TOKEN_STRING ? 's'
                      : tok[i].kind == EC_TOKEN_NUMBER ? 'n' : tok[i].kind == EC_TOKEN_NAMESPACE ? 'p' : 'm';
            if (tok[i].pos + tok[i].len <= n) memset(g_pic + w + tok[i].pos, kind, tok[i].len);
        }
        record(tok, k, ln);
        w += n;
        ln++;
        if (!nl) break;
        g_pic[w++] = '|';
        p = nl + 1;
    }
    g_pic[w] = '\0';
    return g_pic;
}

/* lexes `text` with the current syntax (and the host, when given) and
 * compares the picture with `want` */
static void lex(const ec_syntax *host, const char *text, const char *want) {
    const char *got = picture(host, text);
    if (strcmp(got, want) != 0) {
        printf("  text: |%s|\n  want: |%s|\n  got:  |%s|\n", text, want, got);
        for (size_t i = 0; i < g_ntok; i++)
            printf("  token %lu: line %lu, byte %lu, len %lu, kind %d\n", (unsigned long)i, (unsigned long)g_tokline[i],
                   (unsigned long)g_tok[i].pos, (unsigned long)g_tok[i].len, (int)g_tok[i].kind);
        ec_test_failures++;
    }
}

static void test_parse(void) {
    char err[128] = "";
    ec_syntax t;
    load(STX_C);
    CHECK_STR(g_s.title, "T");
    CHECK(g_s.quote1 == '\'' && g_s.quote2 == '"');
    CHECK(!g_s.continue_quote && !g_s.closing_quote && !g_s.case_sensitive);
    CHECK(g_s.nested && g_s.escape == '\\');
    CHECK(g_s.number_pattern == EC_NUMBER_CPP && g_s.special == EC_SPECIAL_NONE);
    CHECK_STR(g_s.line_comment[0], "//");
    CHECK(!g_s.line_comment_bol[0] && g_s.line_comment[1] == NULL);
    CHECK_STR(g_s.block_on[0], "/*");
    CHECK_STR(g_s.block_off[0], "*/");
    CHECK_STR(g_s.group_name[0], "Reserved");
    CHECK_STR(g_s.group_name[1], "Types");
    CHECK(g_s.nwords == 4);
    CHECK_STR(g_s.words[2].text, ";odd");       /* the ^ is the escape, not part of the keyword */
    CHECK(ec__lookup(&g_s, "INT", 3) && ec__lookup(&g_s, "INT", 3)->group == 0);   /* #CASE=n */
    CHECK(ec__lookup(&g_s, "size_t", 6) && ec__lookup(&g_s, "size_t", 6)->group == 1);
    CHECK(ec__lookup(&g_s, "integer", 7) == NULL);
    CHECK_STR(ec_syntax_comment_prefix(&g_s), "//");

    /* the title opens the file; without it nothing loads */
    ec_syntax_init(&t);
    CHECK(!PARSE(&t, "#CASE=y\n#TITLE=late\n") && err[0]);
    /* a BOM, CRLF line endings, comment lines, a statement the help does not
     * know, values that are Y or yes, eleven groups */
    CHECK(PARSE(&t, "\xEF\xBB\xBF#TITLE=Weird\r\n; a comment\r\n#UNKNOWN_THING=1\r\n#CASE=Y\r\n#CONTINUE_QUOTE=yes\r\n"
                    "#LINECOMMENT2=^!REM\r\n#QUOTATION1=\r\n#KEYWORD=One\r\n;a\r\n^;b\r\n^#c\r\n#KEYWORD=Two\r\n"
                    "#KEYWORD=Three\r\n#KEYWORD=Four\r\n#KEYWORD=Five\r\n#KEYWORD=Six\r\n#KEYWORD=Seven\r\n#KEYWORD=Eight\r\n"
                    "#KEYWORD=Nine\r\n#KEYWORD=Ten\r\nx\r\n#KEYWORD=Eleven\r\ny\r\n"));
    CHECK_STR(t.title, "Weird");
    CHECK(t.case_sensitive && t.continue_quote);
    CHECK_STR(t.line_comment[1], "REM");
    CHECK(t.line_comment_bol[1] && !t.line_comment_bol[0]);
    CHECK(t.quote1 == '\0');                            /* a statement with no value takes the character away */
    CHECK_STR(t.group_name[9], "Ten");                      /* only ten groups */
    CHECK(t.nwords == 3);                               /* ;b and #c in group one (the ;a line is a comment), x in group ten; y is past the tenth */
    CHECK(ec__lookup(&t, "#c", 2) && ec__lookup(&t, "#c", 2)->group == 0);
    CHECK(ec__lookup(&t, ";b", 2) && ec__lookup(&t, ";b", 2)->group == 0);
    CHECK(ec__lookup(&t, "x", 1) && ec__lookup(&t, "x", 1)->group == 9);
    CHECK(ec__lookup(&t, "y", 1) == NULL);
    CHECK(ec__lookup(&t, "B", 1) == NULL);              /* #CASE=y */
    CHECK_STR(ec_syntax_comment_prefix(&t), "REM");
    ec_syntax_free(&t);

    /* one that names its delimiters gets those */
    ec_syntax_init(&t);
    CHECK(PARSE(&t, "#TITLE=D\n#DELIMITER=,\n#KEYWORD=K\nab\n"));
    CHECK_STR(t.delimiters, ",");
    ec_syntax_free(&t);
}

static void test_comments_and_strings(void) {
    load(STX_C);
    lex(NULL, "int x = 1; // hi", "000.....n..ccccc");
    lex(NULL, "a /* b\nc */ d", "..cccc|cccc..");               /* a block comment runs over the line break */
    lex(NULL, "/* a /* b */ c */ d", "ccccccccccccccccc..");   /* and nests */
    lex(NULL, "/* a\n/* b\n*/ */ c", "cccc|cccc|ccccc..");     /* two open, two closed */
    lex(NULL, "/* a\n/* b\n*/ c", "cccc|cccc|cccc");           /* two open, one closed: still inside */
    lex(NULL, "// /* not open", "cccccccccccccc");            /* a line comment swallows everything after it */
    lex(NULL, "x = \"a/*b\"; // x", "....ssssss..cccc");       /* what is in a string is not a comment */
    lex(NULL, "x = \"abc", "....ssss");                        /* unterminated: to the end of the line */
    lex(NULL, "\"a\\\"b\" \"a\\\\\" c", "ssssss.sssss..");
    lex(NULL, "'a\\'b' x", "ssssss..");
    lex(NULL, "a /*", "..cc");                               /* still open at the end of the line */
    lex(NULL, "integer returns INT8 xint", plain("integer returns INT8 xint"));   /* a keyword is a whole word */
    lex(NULL, "INT Return size_t;", "000.000000.111111.");
    lex(NULL, "caf\u00e9 int", "......000");                   /* a word with a character outside ASCII */
    /* a keyword that begins with a delimiter only comes out when it is not one */
    load("#TITLE=X\n#DELIMITER=,\n#KEYWORD=K\n^;odd\nint\n");
    lex(NULL, ";odd,int xint", "0000.000.....");
}

static void test_numbers(void) {
    load(STX_C);
    lex(NULL, "0x1F", "nnnn");
    lex(NULL, "12 1.5e+3", "nn.nnnnnn");
    lex(NULL, ".5 100UL", ".n.nnnnn");                        /* the dot is a delimiter here: .5 is a number after it */
    lex(NULL, "abc12 x1 12abc", plain("abc12 x1 12abc"));
    lex(NULL, "int1 (2)", "......n.");
    load("#TITLE=N\n#KEYWORD=K\nk\n");
    lex(NULL, "3 3.5 0x10", "n.nnn.....");                     /* no pattern named: digits and a fraction */
    load("#TITLE=P\n#NUMBER_PATTERN=pas\n#KEYWORD=K\nk\n");
    lex(NULL, "$FF 12 $", "nnn.nn..");
    load("#TITLE=A\n#NUMBER_PATTERN=asm\n#KEYWORD=K\nk\n");
    lex(NULL, "0FFh 101b 777o 12", "nnnn.nnnn.nnnn.nn");
    /* CSS: the dot and the hash are not delimiters there */
    load("#TITLE=C\n#NUMBER_PATTERN=css\n#DELIMITER=#,(){}[]-+*%/=\"'~!&|<>?:;\n#KEYWORD=K\nk\n");
    lex(NULL, "12px 1.5em 50% #1a2b3c .5em", "nnnn.nnnnn.nnn.nnnnnnn.nnnn");
}

static void test_rules(void) {
    load("#TITLE=B\n#LINECOMMENT=^!REM\n#QUOTATION1=\n#QUOTATION2=\n");
    lex(NULL, "REM x", "ccccc");                              /* ^!: only at the start of the line */
    lex(NULL, "  REM x", plain("  REM x"));
    lex(NULL, "a REM", plain("a REM"));
    load("#TITLE=Q\n#CONTINUE_QUOTE=y\n#KEYWORD=K\nk\n");
    lex(NULL, "x = \"ab\ncd\"; k", "....sss|sss..0");          /* the string runs on */
    lex(NULL, "'a\nb' k", "ss|ss.0");
    load("#TITLE=Q\n#CHECK_CLOSINGQUOTE=y\n#KEYWORD=K\nk\n");
    lex(NULL, "x = \"abc", plain("x = \"abc"));                /* no closing quotation mark: not a string */
    lex(NULL, "x = \"a\" k", "....sss.0");
    load("#TITLE=S\n#CASE=y\n#KEYWORD=K\nint\n");
    lex(NULL, "INT int", "....000");
    /* a word after a prefix character, or before a suffix character */
    load("#TITLE=P\n#PREFIX1=$\n#DELIMITER=$ ,(){}[]\n#KEYWORD=K\nk\n");
    lex(NULL, "$x $ k$", "mm...0.");
    load("#TITLE=S\n#SUFFIX1=?\n#KEYWORD=K\nk\n");
    lex(NULL, "x? k? y", "mm.0...");
}

static void test_go_packages(void) {
    load("#TITLE=Go\n#SPECIAL_STX=go\n#CASE=y\n#LINECOMMENT=//\n#COMMENTON=/*\n#COMMENTOFF=*/\n"
         "#KEYWORD=Keywords\npackage\nreturn\nimport\n#KEYWORD=Builtins\nlen\n");
    CHECK(g_s.special == EC_SPECIAL_GO);
    lex(NULL, "package main", "0000000.pppp");
    lex(NULL, "package\tlen; len", "0000000.ppp..111");
    lex(NULL, "package /* docs\n */ café_2", "0000000.ccccccc|ccc.ppppppp");
    lex(NULL, "package // docs\n\nexample", "0000000.ccccccc||ppppppp");
    lex(NULL, "// package skipped\nplain", "cccccccccccccccccc|.....");
    lex(NULL, "\"package ignored\"\nplain", "sssssssssssssssss|.....");
    lex(NULL, "package 0 name", "0000000.n.....");
    lex(NULL, "package return name", "0000000.000000.....");
    lex(NULL, "package; body", "0000000......");
    lex(NULL, "package _\nimport \"fmt\"\nfmt.Println()", "0000000..|000000.sssss|.............");
    lex(NULL, "package \"bad\" name", "0000000.sssss.....");
    lex(NULL, "Package name\nsubpackage other", "............|................");
    load("#TITLE=Other\n#KEYWORD=Keywords\npackage\n");
    lex(NULL, "package plain", "0000000......");
}

static void test_html(void) {
    char err[128] = "";
    load(STX_HTML);
    CHECK(g_s.nwords == 3 && ec__lookup(&g_s, "class", 5) && ec__lookup(&g_s, "class", 5)->group == 1);
    lex(NULL, "<body class=x> body <div>", ".0000.11111..........000.");
    ec_syntax_free(&g_host);
    ec_syntax_init(&g_host);
    CHECK(PARSE(&g_host, "#TITLE=H\n#SPECIAL_STX=html\n#DELIMITER=<>\n#COMMENTON=<!--\n#COMMENTOFF=-->\n#KEYWORD=T\nb\n"));
    load(STX_PHP);
    lex(&g_host, "<b> <? if /* x\ny */ $a ?> <b>", ".0..mm.00.cccc|cccc....mm..0.");
    lex(&g_host, "<? if\nx ?>", "mm.00|..mm");                 /* the script runs over the line break */
    lex(&g_host, "<!-- a <? b --> c\nx ?> y", "cccccccmm........|..mmcc");   /* the script opens inside an HTML comment too; it ends at the ?> of the next line, and the comment goes on there */
    lex(NULL, "<b> <? if ?> <b>", "....mm.00.mm....");        /* without a host syntax the text around the script is plain */
    CHECK_STR(ec_syntax_comment_prefix(&g_s), "//");
}

static void test_autocomplete_quote(void) {
    const char *text = "\"a\\\"inside\" outside // \"comment";
    ec_doc d;
    ec_lex_cache cache = {0};
    ec_lexer lx = { &g_s, NULL };
    ec_doc_init(&d);
    load(STX_C);
    CHECK(!g_s.autocomplete_quote);
    CHECK(ec_doc_set_text(&d, text, strlen(text)));
    size_t inside = (size_t)(strstr(text, "inside") - text) + strlen("inside");
    CHECK(!ec_syntax_can_complete(&lx, &d, &cache, inside));
    CHECK(ec_syntax_can_complete(&lx, &d, &cache, (size_t)(strstr(text, "outside") - text)));
    CHECK(ec_syntax_can_complete(&lx, &d, &cache, d.len)); /* quotes in a comment */
    ec_lex_cache_free(&cache);
    load(STX_C "#AUTOCOMPLETE_QUOTE=Y\n");
    CHECK(g_s.autocomplete_quote && ec_syntax_can_complete(&lx, &d, &cache, inside));
    ec_lex_cache_free(&cache);

    char err[128] = "";
    ec_syntax_free(&g_host);
    ec_syntax_init(&g_host);
    CHECK(PARSE(&g_host, STX_HTML "#AUTOCOMPLETE_QUOTE=y\n"));
    load(STX_PHP "#AUTOCOMPLETE_QUOTE=n\n");
    lx.host = &g_host;
    text = "<b class=\"host\"> <? \"open\nscript\" ?>";
    CHECK(ec_doc_set_text(&d, text, strlen(text)));
    CHECK(ec_syntax_can_complete(&lx, &d, &cache, (size_t)(strstr(text, "host") - text) + strlen("host")));
    CHECK(!ec_syntax_can_complete(&lx, &d, &cache, (size_t)(strstr(text, "script") - text) + strlen("script")));
    CHECK(ec_syntax_can_complete(&lx, &d, &cache, d.len));
    ec_lex_cache_free(&cache);
    ec_doc_free(&d);
}

static void test_tokens(void) {
    load(STX_C);
    ec_lexer lx;
    ec_lex_state st;
    ec_token tok[2], one;
    size_t n = 99;
    lx.syn = &g_s;
    lx.host = NULL;
    st = ec_lex_start(&lx);
    /* too few tokens: those that fit are right */
    CHECK(!ec_syntax_line(&lx, "\"a\" \"b\"", 7, &st, &one, 1, &n) && n == 1);
    CHECK(one.pos == 0 && one.len == 3 && one.kind == EC_TOKEN_STRING);
    /* a string that runs on leaves its state, and the next line goes on with it */
    load("#TITLE=Q\n#CONTINUE_QUOTE=y\n#KEYWORD=K\nk\n");
    lx.syn = &g_s;
    st = ec_lex_start(&lx);
    CHECK(ec_syntax_line(&lx, "\"ab", 3, &st, tok, 2, &n) && n == 1 && tok[0].kind == EC_TOKEN_STRING && tok[0].len == 3 && st.quote == '"');
    CHECK(ec_syntax_line(&lx, "cd\" k", 5, &st, tok, 2, &n) && n == 2);
    CHECK(tok[0].kind == EC_TOKEN_STRING && tok[0].pos == 0 && tok[0].len == 3);
    CHECK(tok[1].kind == EC_TOKEN_KEYWORD && tok[1].pos == 4 && tok[1].len == 1 && st.quote == 0);
    /* the comment prefix falls back on the block comment */
    load("#TITLE=B\n#COMMENTON=<!--\n#COMMENTOFF=-->\n");
    CHECK_STR(ec_syntax_comment_prefix(&g_s), "<!--");
    load("#TITLE=N\n");
    CHECK(ec_syntax_comment_prefix(&g_s) == NULL);
}

static void test_cache(void) {
    load(STX_C);
    ec_lexer lx;
    ec_doc d;
    ec_lex_cache c;
    ec_lex_state st;
    const char *text = "a\n/*\nc\nc\n*/\nx\n";
    char *big;
    lx.syn = &g_s;
    lx.host = NULL;
    memset(&c, 0, sizeof c);
    ec_doc_init(&d);
    CHECK(ec_doc_set_text(&d, text, strlen(text)));
    CHECK(ec_lex_state_at(&lx, &d, &c, 0, &st) && st.comment == 0 && c.count == 1);
    CHECK(ec_lex_state_at(&lx, &d, &c, 2, &st) && st.comment == 1 && c.count == 3);
    CHECK(ec_lex_state_at(&lx, &d, &c, 5, &st) && st.comment == 0 && c.count == 6);
    /* an edit on line 3 keeps what is known of the lines before it */
    CHECK(ec_doc_insert(&d, ec_doc_line_start(&d, 3), "z", 1) && d.edit_line == 3);
    CHECK(ec_lex_state_at(&lx, &d, &c, 5, &st) && st.comment == 0 && c.count == 6);
    /* taking the opener away: line 2 is no longer in a comment */
    CHECK(ec_doc_replace(&d, ec_doc_line_start(&d, 1), 2, "xx", 2) && d.edit_line == 1);
    CHECK(ec_lex_state_at(&lx, &d, &c, 2, &st) && st.comment == 0 && c.count == 3);
    /* and undo brings it back */
    CHECK(ec_doc_undo(&d, NULL) && ec_lex_state_at(&lx, &d, &c, 2, &st) && st.comment == 1);
    /* two edits with no look in between: nothing is known to hold; the result is the same */
    CHECK(ec_doc_insert(&d, ec_doc_line_start(&d, 4), "y", 1));
    CHECK(ec_doc_insert(&d, ec_doc_line_start(&d, 4), "y", 1));
    CHECK(ec_lex_state_at(&lx, &d, &c, 4, &st) && st.comment == 1 && c.count == 5);
    /* a whole new text */
    CHECK(ec_doc_set_text(&d, "x\n", 2));
    CHECK(ec_lex_state_at(&lx, &d, &c, 0, &st) && st.comment == 0 && c.count == 1);
    /* a line longer than the pieces the cache lexes in */
    big = (char *)malloc(6000);
    if (big) {
        memset(big, 'a', 6000);
        big[0] = '/';
        big[1] = '*';
        big[4000] = '*';
        big[4001] = '/';
        /* the state at the start of the line after the long one tells whether the comment closed */
        CHECK(ec_doc_set_text(&d, big, 6000) && ec_lex_state_at(&lx, &d, &c, 1, &st) && st.comment == 0);
        big[4000] = 'a';
        big[4001] = 'a';
        CHECK(ec_doc_set_text(&d, big, 6000) && ec_lex_state_at(&lx, &d, &c, 1, &st) && st.comment == 1);
        free(big);
    }
    ec_lex_cache_free(&c);
    ec_doc_free(&d);
}

int main(int argc, char **argv) {
    ec_test_start();
    /* a syntax file to try the reader on: prints what it made of the file */
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        ec_syntax s;
        char *buf, err[128] = "";
        long n;
        if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        buf = (char *)malloc((size_t)n + 1);
        if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { printf("cannot read\n"); return 2; }
        fclose(f);
        ec_syntax_init(&s);
        if (!ec_syntax_parse(&s, buf, (size_t)n, err, sizeof err)) { printf("FAILED: %s\n", err); return 1; }
        printf("title: %s\nkeywords: %lu in groups:", s.title, (unsigned long)s.nwords);
        for (int k = 0; k < EC_SYNTAX_GROUPS; k++) if (s.group_name[k]) printf(" [%s]", s.group_name[k]);
        printf("\nline comments: %s%s | block: %s%s | nested: %d | case: %d | quotes: %c%c continue: %d closing: %d\n",
               s.line_comment[0] ? s.line_comment[0] : "", s.line_comment_bol[0] ? " (bol)" : "",
               s.block_on[0] ? s.block_on[0] : "", s.block_off[0] ? s.block_off[0] : "", s.nested, s.case_sensitive,
               s.quote1 ? s.quote1 : '-', s.quote2 ? s.quote2 : '-', s.continue_quote, s.closing_quote);
        printf("number pattern: %d | special: %d | html embedded: %d (%s / %s) | delimiters: %s\n", s.number_pattern, s.special,
               s.html_embedded, s.script_begin ? s.script_begin : "", s.script_end ? s.script_end : "", s.delimiters);
        ec_syntax_free(&s);
        free(buf);
        return 0;
    }
    test_parse();
    test_comments_and_strings();
    test_numbers();
    test_rules();
    test_go_packages();
    test_html();
    test_autocomplete_quote();
    test_tokens();
    test_cache();
    ec_syntax_free(&g_s);
    ec_syntax_free(&g_host);
    return TEST_RESULT("ec_syntax");
}
