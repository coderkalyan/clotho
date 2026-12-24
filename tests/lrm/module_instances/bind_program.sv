// 23.11: a program can be bound into a module.
program prog(input logic [7:0] d);
  initial #1 $display("d=%h", d);
endprogram

module tgt;
  logic [7:0] v = 8'h11;
endmodule

module top;
  tgt a();
  bind tgt prog p(v);
endmodule
