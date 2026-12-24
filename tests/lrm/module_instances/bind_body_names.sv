// 23.11: bind instantiates a module, so names in the body of that module are still
// resolved where the module is declared, not in the target.
logic [7:0] v = 8'h11;

module mon;
  initial #1 $display("v=%h", v);
endmodule

module tgt;
  logic [7:0] v = 8'h22;
endmodule

module top;
  tgt a();
  bind tgt mon chk();
endmodule
