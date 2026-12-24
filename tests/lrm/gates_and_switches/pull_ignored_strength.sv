// 28.10: strength0 on a pullup and strength1 on a pulldown are ignored, in either order.
module top;
  wire a, b, c, d;
  pullup   (weak0, strong1) u1 (a);
  pullup   (strong1, weak0) u2 (b);
  pulldown (weak0, strong1) u3 (c);
  pulldown (strong1, weak0) u4 (d);
  initial #1 $display("%v %v %v %v", a, b, c, d);
endmodule
