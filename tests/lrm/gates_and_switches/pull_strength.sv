// 28.10: pull sources have pull strength by default, or else the strength specified.
module top;
  wire a, b, c, d, e;
  pullup u1 (a);
  pulldown u2 (b);
  pullup (strong1) u3 (c), u4 (d);
  pulldown (weak0) u5 (e);
  initial #1 $display("%v %v %v %v %v", a, b, c, d, e);
endmodule
