// Every formal argument left without an actual one shall have a default
// (22.5.1). Here b has one and c has none.
`define M(a=5, b=6, c) $display("%0d %0d", a, b, c)
module t;
  initial `M(1);
endmodule
