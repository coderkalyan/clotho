// 20.7: with a variable dimension, each instance answers for its own bounds.
module sub #(parameter int W = 8, parameter int N = 3);
  logic [W-1:0] m [N];
  int           s [1:2];
  initial begin
    for (int d = 1; d <= 2; d++) s[d] = $size(m, d);
  end
endmodule

module top;
  sub          u0();
  sub #(16, 5) u1();
  initial begin
    #1;
    $display("default %0d %0d", u0.s[1], u0.s[2]);
    $display("overridden %0d %0d", u1.s[1], u1.s[2]);
  end
endmodule
