---
title: Unsupported construct
summary: The design uses something Clotho cannot yet simulate correctly.
severity: error
reason: unsupported
origin: clotho
code: [src/Diagnostic.h]
---

Clotho refuses a construct it cannot simulate correctly rather than run the
design and produce a wrong result. The message names the construct, and the
location points at it.

## Fix

Rewrite the construct in a supported form.
[Language support](/docs/language-support/) lists what is missing.
