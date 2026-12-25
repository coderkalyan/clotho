// 10.9: a pattern needs a self-determined type on the other side, which another pattern lacks.
module top;
  int a = 1, b = 2;
  initial begin
    '{a, b} = '{b, a};
    $display("%0d %0d", a, b);
  end
endmodule
