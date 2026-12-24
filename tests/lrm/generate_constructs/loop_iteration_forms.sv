// 27.3: genvar_iteration takes any assignment operator and prefix or postfix ++ and --.
module top;
  genvar a, b, c, d;
  for (a = 0; a < 5; a += 2) begin : ga
    initial #(10 + a) $display("a %0d", a);
  end
  for (b = 0; b < 2; ++b) begin : gb
    initial #(20 + b) $display("b %0d", b);
  end
  for (c = 2; c > 0; c--) begin : gc
    initial #(30 + c) $display("c %0d", c);
  end
  for (d = 1; d < 8; d <<= 1) begin : gd
    initial #(40 + d) $display("d %0d", d);
  end
endmodule
