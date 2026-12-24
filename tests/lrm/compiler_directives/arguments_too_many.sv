// A usage shall not have more actual arguments than the macro has formals, even
// empty ones (22.5.1).
`define D(x, y) $display("start", x, y, "end")
module t;
  initial `D(,,);
endmodule
