# Security

bplus does not open a file and does not open a socket. Keys and values live in the process heap until the tree is destroyed.

`audit` is a consistency check, not a security boundary. Do not put secrets in the tree and then print it.

Report a defect as a GitHub issue. Use a private security advisory on this repository if the report should stay private.
