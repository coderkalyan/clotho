// 23.11: a bound instance acts as if it stood at the very end of the target, so .* reaches
// all declarations of the target, up to the last.
module top;
  logic [7:0] early = 8'hAA;
  tgt a();
  bind tgt mon chk(.*);
  initial #1 $display("early=%h late=%h", a.chk.early, a.chk.late);
endmodule

module tgt;
  logic [7:0] early = 8'h01;
  initial #2 $display("tgt runs");
  logic [7:0] late = 8'h02;
endmodule

module mon(input logic [7:0] early, input logic [7:0] late = 8'hEE);
endmodule
