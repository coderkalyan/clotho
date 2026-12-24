// An explicit port cannot take the name of another port, though nothing inside the
// module is declared twice.
module m(input p, input .p(r)); wire r; endmodule
