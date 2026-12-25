// 10.9: a typed pattern on the left takes an array of its type. It also gives a pattern on the
// right its type, and that pattern is evaluated whole before any member on the left is written.
module top;
  typedef byte triple_t [3];
  triple_t v = '{1, 2, 3};
  byte a, b, c;
  initial begin
    triple_t'{a, b, c} = v;
    $display("from array: a=%0d b=%0d c=%0d", a, b, c);
    triple_t'{c, a, b} = '{a + 1, b + 1, c + 1};
    $display("from pattern: a=%0d b=%0d c=%0d", a, b, c);
  end
endmodule
