// 10.9, 10.4.2: a pattern can be the target of a nonblocking assignment, which writes it later.
module top;
  int v [2] = '{5, 6};
  int a = 1, b = 2;
  initial begin
    '{a, b} <= v;
    $display("a=%0d b=%0d", a, b);
    #1 $display("a=%0d b=%0d", a, b);
  end
endmodule
