// 7.5.1, 10.9: an assignment pattern prefixed with a type is an array expression, so it
// can be the initialization expression.
module test;
  typedef int da_t[];
  int d[];
  initial begin
    d = new[4](da_t'{1, 2, 3});
    $display("%0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
  end
endmodule
