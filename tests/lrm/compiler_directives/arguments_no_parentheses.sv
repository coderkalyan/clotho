// A macro with arguments shall be used with parentheses, even if every argument
// has a default (22.5.1).
`define M(a=5, b=6) $display("%0d %0d", a, b)
module t;
  initial `M;
endmodule
