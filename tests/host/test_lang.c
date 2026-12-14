/* Host tests for the Hydrogen language (ADR 0012).
 * Usage: test_lang <examples dir> <expected dir> */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hl.h"

static int checks, failures;
static char out[65536];
static size_t out_len;
static const char *input;

void *hl_alloc(size_t size)
{
    return calloc(1, size);
}

void hl_output(const char *s, size_t len)
{
    if (out_len + len < sizeof out) {
        memcpy(out + out_len, s, len);
        out_len += len;
        out[out_len] = '\0';
    }
}

long hl_input_line(char *buf, size_t max)
{
    if (input == NULL || *input == '\0') {
        return -1;
    }
    size_t n = 0;
    while (input[n] != '\0' && input[n] != '\n' && n + 1 < max) {
        n++;
    }
    memcpy(buf, input, n);
    input += n + (input[n] == '\n');
    return (long)n;
}

/* Compile and run; result: output, then "!" and the error if any. */
static const char *run(const char *src, const char *in)
{
    static char result[70000];
    char err[256] = "";
    struct hl_program *p;
    out_len = 0;
    out[0] = '\0';
    input = in;
    if (hl_compile(src, strlen(src), &p, err, sizeof err) != 0) {
        snprintf(result, sizeof result, "!%s", err);
        return result;
    }
    int r = hl_run(p, err, sizeof err);
    snprintf(result, sizeof result, "%s%s%s", out, r ? "!" : "", r ? err : "");
    return result;
}

static void expect_run(int line, const char *src, const char *in, const char *want)
{
    const char *got = run(src, in);
    checks++;
    if (strcmp(got, want) != 0) {
        failures++;
        printf("FAIL line %d\n  want: [%s]\n  got:  [%s]\n", line, want, got);
    }
}

#define RUN(src, want) expect_run(__LINE__, src, NULL, want)
#define RUN_IN(src, in, want) expect_run(__LINE__, src, in, want)
#define P(body) "algorithme T\n" body
#define MAIN(decls, body) P("variables\n" decls "\ndebut\n" body "\nfin\n")

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = calloc(1, (size_t)n + 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        n = 0;
    }
    fclose(f);
    return buf;
}

static void example(const char *dir, const char *exp, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.hy", dir, name);
    char *src = read_file(path);
    snprintf(path, sizeof path, "%s/%s.in", exp, name);
    char *in = read_file(path);
    snprintf(path, sizeof path, "%s/%s.out", exp, name);
    char *want_out = read_file(path);
    snprintf(path, sizeof path, "%s/%s.err", exp, name);
    char *want_err = read_file(path);
    checks++;
    if (src == NULL) {
        failures++;
        printf("FAIL example %s: no source\n", name);
        return;
    }
    char want[70000];
    size_t el = want_err != NULL ? strlen(want_err) : 0;
    if (el > 0 && want_err[el - 1] == '\n') {
        want_err[el - 1] = '\0';
    }
    snprintf(want, sizeof want, "%s%s%s", want_out != NULL ? want_out : "", want_err != NULL ? "!" : "",
             want_err != NULL ? want_err : "");
    const char *got = run(src, in);
    if (strcmp(got, want) != 0) {
        failures++;
        printf("FAIL example %s\n  want: [%s]\n  got:  [%s]\n", name, want, got);
    }
}

int main(int argc, char **argv)
{
    /* Output, literals, accents and keywords in any case. */
    RUN(P("début\n écrire(\"a\", 1, vrai, faux, -5)\nfin\n"), "a1vraifaux-5\n");
    RUN(P("DEBUT\n ECRIRE(\"x\")\nFIN\n"), "x\n");
    RUN(P("debut\nécrire()\nfin"), "\n");
    RUN(P("debut\n ecrire(\"\\\"q\\\" \\\\ ok\")\nfin\n"), "\"q\" \\ ok\n");
    /* Arithmetic and precedence. */
    RUN(P("debut\n ecrire(1 + 2 * 3, \" \", (1 + 2) * 3, \" \", 7 / 2, \" \", 7 mod 3, \" \", -7 / 2, \" \", - -4)\nfin"),
        "7 9 3 1 -3 4\n");
    RUN(P("debut\n ecrire(9223372036854775807 + 1)\nfin"), "-9223372036854775808\n");
    /* Comparisons and logic. */
    RUN(P("debut\n ecrire(1 < 2, 2 <= 2, 3 > 4, 4 >= 5, 1 = 1, 1 <> 1)\nfin"), "vraivraifauxfauxvraifaux\n");
    RUN(P("debut\n ecrire(vrai et faux, vrai ou faux, non vrai, non 1 > 2 et vrai)\nfin"), "fauxvraifauxvrai\n");
    RUN(P("debut\n ecrire(\"ab\" = \"ab\", \"ab\" <> \"ab\", \"a\" = \"ab\")\nfin"), "vraifauxfaux\n");
    /* Variables and the three assignment spellings. */
    RUN(MAIN("x, y : entier\n s : chaine\n b : booleen",
             "x <- 2\ny := x * 10\ns ← \"ok\"\nb <- y > 15\necrire(x, \" \", y, \" \", s, \" \", b)"),
        "2 20 ok vrai\n");
    RUN(MAIN("x : entier\n s : chaine\n b : booleen", "ecrire(x, \"[\", s, \"]\", b)"), "0[]faux\n");
    /* Strings. */
    RUN(MAIN("s : chaine", "s <- \"Hydro\" + \"gen\"\necrire(s, \" \", longueur(s), \" \", chaine(-12) + \"!\")"),
        "Hydrogen 8 -12!\n");
    RUN(P("debut\n ecrire(entier(\" 42 \") + 1, entier(\"-7\"))\nfin"), "43-7\n");
    /* Control flow. */
    RUN(MAIN("i : entier", "pour i de 1 a 3 faire\n ecrire(i)\n fin pour"), "1\n2\n3\n");
    RUN(MAIN("i : entier", "pour i de 10 à 1 pas -4 faire\n ecrire(i)\n fin pour"), "10\n6\n2\n");
    RUN(MAIN("i : entier", "pour i de 5 a 1 faire\n ecrire(i)\n fin pour\necrire(\"fin\", i)"), "fin5\n");
    RUN(MAIN("i : entier", "i <- 3\ntant que i > 0 faire\n ecrire(i)\n i <- i - 1\nfin tant que"), "3\n2\n1\n");
    RUN(MAIN("i : entier", "repeter\n i <- i + 2\njusqu'à i >= 5\necrire(i)"), "6\n");
    RUN(MAIN("i : entier", "répéter\n i <- i + 1\njusqu’à i = 2\necrire(i)"), "2\n");
    RUN(MAIN("i : entier", "pour i de 1 a 4 faire\n si i = 1 alors\n ecrire(\"un\")\n sinon si i = 2 alors\n ecrire(\"deux\")\n sinon\n ecrire(\"autre\")\n fin si\nfin pour"),
        "un\ndeux\nautre\nautre\n");
    RUN(MAIN("i : entier", "si faux alors\n ecrire(1)\nfin si\necrire(2)"), "2\n");
    /* Arrays (indexes from 1). */
    RUN(MAIN("t : tableau[3] de entier\n i : entier", "pour i de 1 a 3 faire\n t[i] <- i * i\nfin pour\necrire(t[1] + t[2] + t[3])"),
        "14\n");
    /* Functions and procedures. */
    RUN(P("fonction carre(x : entier) : entier\ndebut\n retourner x * x\nfin\n"
          "procedure dire(m : chaine, n : entier)\nvariables\n k : entier\ndebut\n pour k de 1 a n faire\n ecrire(m)\n fin pour\nfin\n"
          "debut\n dire(\"hey\", 2)\n ecrire(carre(carre(3)))\n carre(2)\nfin"),
        "hey\nhey\n81\n");
    RUN(P("fonction fib(n : entier) : entier\ndebut\n si n < 2 alors\n retourner n\n fin si\n retourner fib(n - 1) + fib(n - 2)\nfin\n"
          "debut\n ecrire(fib(20))\nfin"),
        "6765\n");
    RUN(P("procedure p()\ndebut\n ecrire(1)\n retourner\n ecrire(2)\nfin\ndebut\n p()\nfin"), "1\n");
    /* Input. */
    RUN_IN(MAIN("s : chaine", "s <- lire()\necrire(\"[\", s, \"]\")\ns <- lire()\necrire(\"[\", s, \"]\")"), "abc\n",
           "[abc]\n[]\n");

    /* Compile errors: French messages with line and column. */
    RUN("debut\nfin", "!ligne 1, colonne 1 : 'algorithme' attendu");
    RUN(P("debut\n ecrire(x)\nfin"), "!ligne 3, colonne 9 : nom inconnu 'x'");
    RUN(MAIN("x : entier", "x <- \"texte\""), "!ligne 5, colonne 6 : affectation : entier attendu, chaine trouve");
    RUN(MAIN("x : entier", "si x alors\nfin si"), "!ligne 5, colonne 4 : condition : booleen attendu, entier trouve");
    RUN(P("debut\n ecrire(\"a\" + 1)\nfin"), "!ligne 3, colonne 13 : pour coller un nombre a une chaine, utilisez chaine(nombre)");
    RUN(P("debut\n ecrire(\"a\" < \"b\")\nfin"), "!ligne 3, colonne 13 : les chaines se comparent seulement avec = et <>");
    RUN(MAIN("x, x : entier", ""), "!ligne 3, colonne 4 : 'x' est deja declaree");
    RUN(P("fonction f(a : entier) : entier\ndebut\n retourner a\nfin\ndebut\n ecrire(f(1, 2))\nfin"),
        "!ligne 7, colonne 9 : mauvais nombre d'arguments pour f (1 attendus)");
    RUN(P("procedure p()\ndebut\nfin\ndebut\n ecrire(p())\nfin"), "!ligne 6, colonne 9 : la procedure 'p' ne renvoie pas de valeur");
    RUN(P("debut\n ecrire(1)"), "!ligne 3, colonne 11 : 'fin' attendu");
    RUN(MAIN("i : entier", "pour i de 1 a 2 faire\nfin si"), "!ligne 6, colonne 5 : 'pour' attendu");
    RUN(P("debut\n ecrire(\"abc)\nfin"), "!ligne 3, colonne 9 : chaine non terminee");
    RUN(P("debut\n ecrire(1 $ 2)\nfin"), "!ligne 3, colonne 11 : caractere inattendu");
    RUN(P("debut\n x\nfin"), "!ligne 3, colonne 2 : nom inconnu 'x'");
    RUN(P("debut\nfin\nencore"), "!ligne 4, colonne 1 : texte apres la fin de l'algorithme");
    RUN(P("debut\n ecrire(99999999999999999999)\nfin"), "!ligne 3, colonne 9 : nombre trop grand");

    /* Runtime errors. */
    RUN(MAIN("a : entier", "ecrire(\"x\")\necrire(10 mod a)"), "x\n!erreur ligne 6 : division par zero");
    RUN(MAIN("t : tableau[2] de entier", "t[3] <- 1"), "!erreur ligne 5 : indice hors du tableau : 3");
    RUN(MAIN("t : tableau[2] de entier", "ecrire(t[0])"), "!erreur ligne 5 : indice hors du tableau : 0");
    RUN(P("debut\n ecrire(entier(\"12a\"))\nfin"), "!erreur ligne 3 : ce texte n'est pas un nombre entier : 12a");
    RUN(P("fonction f(n : entier) : entier\ndebut\n retourner f(n + 1)\nfin\ndebut\n ecrire(f(0))\nfin"),
        "!erreur ligne 4 : trop d'appels imbriques (recursion infinie ?)");
    RUN(P("fonction f(n : entier) : entier\ndebut\n si n > 0 alors\n retourner 1\n fin si\nfin\ndebut\n ecrire(f(0))\nfin"),
        "!erreur ligne 7 : la fonction s'est terminee sans retourner de valeur : f");

    /* The example programs shipped in /usr/share/exemples. */
    if (argc == 3) {
        static const char *const names[] = { "bonjour", "factorielle", "fizzbuzz", "tri", "mystere", "erreur", "division" };
        for (size_t k = 0; k < sizeof names / sizeof names[0]; k++) {
            example(argv[1], argv[2], names[k]);
        }
    }
    printf("lang tests: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
