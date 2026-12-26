// When std::randomize() fails it returns 0 and all its arguments keep their values, also
// those that the contradiction does not involve (18.6.3, 18.12).
module t;
  bit [15:0] a = 11;
  bit [15:0] b = 22;
  int ret;

  initial begin
    ret = std::randomize(a, b) with { a > 5; a < 3; };
    $display("returned %0d: %0d %0d", ret, a, b);
  end
endmodule
