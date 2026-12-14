# ADR 0003 — Hydrogen Language Compiler Strategy

- **Status:** Proposed
- **Date:** 2026-12-13

## Context
Hydrogen requires a project-owned programming language, but implementing a complete optimizing machine-code backend immediately would delay the OS foundation.

## Proposed decision
Own the language frontend and semantics. Use LLVM as an initial backend, subject to a documented version and license review.

## Project-owned components
- Grammar and language specification.
- Lexer and parser.
- AST.
- Semantic analysis and type checker.
- Module system.
- Hydrogen-specific runtime and standard library.
- Target ABI definition.

## Initial external component
LLVM may perform intermediate representation optimization and target code generation. It must not define the language's semantics.

## Consequences
- The first compiler may run on the host.
- Generated binaries must target Hydrogen's documented ABI and executable environment.
- A native compiler port and self-hosting are later milestones.
- A custom backend may be developed if justified by learning or technical requirements.
