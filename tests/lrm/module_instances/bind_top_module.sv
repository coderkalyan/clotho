// 23.11: a bind directive can stand in the compilation-unit scope, before the modules it
// names, and its target can be a top-level module.
bind top mon chk(v);

module top;
  logic [7:0] v = 8'h11;
endmodule

module mon(input logic [7:0] d);
  initial #1 $display("d=%h", d);
endmodule
