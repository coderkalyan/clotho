// 23.11, 23.3.2.3: .name in a bind does not see a net that another bind declares
// implicitly, because the order of binds is not important.
module tgt;
endmodule

module drv(output wire n);
  assign n = 1'b1;
endmodule

module mon(input wire n);
endmodule

module top;
  tgt a();
  bind tgt drv d1(n);
  bind tgt mon m1(.n);
endmodule
