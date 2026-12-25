// Formals are replaced in the arguments of a macro used in the macro text, each by
// its own actual argument (22.5.1): `RSUB(b, a) is `SUB(a, b), which is a - b.
`define SUB(a, b) (a - b)
`define RSUB(a, b) `SUB(b, a)
module t;
  int a = 1;
  int b = 10;
  initial $display("%0d", `RSUB(b, a));
endmodule
