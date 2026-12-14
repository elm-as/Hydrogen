# ADR 0012: The Hydrogen Language, first version

- **Status:** Proposed
- **Date:** 2026-12-14

## Context
H7 asks for a project-owned language (ROADMAP). The language should read like the French algorithmic pseudocode taught in school: simple, explicit, close to "algorithme / début / fin". Programs must run inside Hydrogen, not only on the build machine. User space has no floating point yet (`-mno-sse`), no allocator, and the console font is ASCII only.

## Decision

### Look and feel
```
algorithme Factorielle

fonction fact(n : entier) : entier
début
    si n <= 1 alors
        retourner 1
    fin si
    retourner n * fact(n - 1)
fin

variables
    i : entier
début
    pour i de 1 à 10 faire
        écrire(i, "! = ", fact(i))
    fin pour
fin
```
- Keywords are French: `algorithme`, `variables`, `début`, `fin`, `si`, `alors`, `sinon`, `tant que`, `faire`, `pour ... de ... à ... pas ...`, `répéter ... jusqu'à`, `fonction`, `procédure`, `retourner`, `et`, `ou`, `non`, `mod`, `vrai`, `faux`.
- Keywords and identifiers ignore accents: `début` and `debut` are the same word (the Hydrogen keyboard types accented letters as their base letter, and source files may be UTF-8). Case is significant for identifiers, not for keywords.
- Assignment: `<-` (also `←` in UTF-8 files, and `:=`). Comparison: `=`, `<>`, `<`, `<=`, `>`, `>=`.
- One statement per line; blocks end with `fin si`, `fin tant que`, `fin pour`, `fin` (no braces, no semicolons).
- Comments: `// ...` to the end of the line.

### Types (first version)
`entier` (64-bit signed), `booléen`, `chaîne` (immutable text, concatenation with `+`), `tableau[n] de entier` (fixed size, bounds checked). `réel` comes after floating point is enabled in user space.

### Built-ins
`écrire(...)` (any number of values, newline at the end), `lire()` (one line as `chaîne`), `entier(chaîne)`, `chaîne(entier)`, `longueur(chaîne)`. Later: files and the window system.

### Implementation
- `hyc`, a compiler written in C17 for this project: lexer, parser to a syntax tree, type checker, then code for **HVM**, a small stack bytecode. Same source builds for the host (tests) and for Hydrogen (`/bin/hyc`).
- `hy`, the HVM interpreter, a normal Hydrogen program: `hy fichier.hy` compiles in memory and runs; `hyc fichier.hy -o fichier.hvm` writes the bytecode.
- Runtime errors stop the program with a French message and the source line: `erreur ligne 12 : division par zéro`, also for out-of-bounds indexes and stack overflow. Compile errors give line and column: `ligne 4, colonne 9 : variable inconnue « totl »`.
- Memory: an arena per run in shared memory (the current page allocator); strings are reference counted.
- Native x86-64 code (directly, or through LLVM as ADR 0003 allows) is a later step. The language and HVM specification stay project-owned.
- A short language guide in French goes in `docs/langage/`.

## Acceptance (H7)
- Host tests: lexer (accents, keywords, numbers, strings), parser (every statement, error positions), type checker (each error), HVM (each instruction).
- Sample programs in `/usr/share/exemples/` (bonjour, factorielle, fizzbuzz, tri à bulles, nombre mystère with `lire`) give the expected output on the host and inside Hydrogen.
- In QEMU: `hy /usr/share/exemples/factorielle.hy` prints the expected lines; a program with a mistake prints the French compile error; a division by zero prints the runtime error and `hy` exits with status 1; the shell and the leak check are unaffected.

## Consequences
- An interpreter first means a working language soon, on every machine Hydrogen runs on; speed comes later with native code.
- No floating point and no dynamic arrays at first; both are planned additions, not removals.
