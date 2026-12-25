// 10.9, 11.4.1: += would make the pattern an operand of +, where a pattern has no type, and an
// array cannot be added.
module top;
  int v [2] = '{1, 2};
  int a = 3, b = 4;
  initial begin
    '{a, b} += v;
    $display("%0d %0d", a, b);
  end
endmodule
