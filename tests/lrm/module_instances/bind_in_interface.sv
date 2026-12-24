// 23.11: a bind directive can stand in an interface.
interface holder;
  bind tgt mon chk(v);
endinterface

module tgt;
  logic [7:0] v = 8'h11;
endmodule

module mon(input logic [7:0] d);
  initial #1 $display("d=%h", d);
endmodule

module top;
  holder h();
  tgt a();
endmodule
