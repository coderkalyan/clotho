// Empty parentheses give one empty actual argument, too few for two formals
// without defaults (22.5.1).
`define D(x, y) $display("start", x, y, "end")
module t;
  initial `D();
endmodule
