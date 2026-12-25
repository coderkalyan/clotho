// A formal argument is used in the macro text as an identifier is (22.5.1),
// so it is not found inside longer identifiers.
`define MIX(a) (a + aa + a_b)
module t;
  int aa = 10;
  int a_b = 100;
  initial $display("%0d", `MIX(1));
endmodule
