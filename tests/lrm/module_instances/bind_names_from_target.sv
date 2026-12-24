// 23.11: the port connections of a bind name objects of the target, not those of the same
// name where the bind stands or in the compilation-unit scope.
logic [7:0] v = 8'hAA;

module tgt;
  logic [7:0] v = 8'hCC;
endmodule

module mon(input logic [7:0] v);
endmodule

module top;
  logic [7:0] v = 8'hBB;
  tgt a();
  bind tgt mon chk(.v);
  initial #1 $display("v=%h", a.chk.v);
endmodule
