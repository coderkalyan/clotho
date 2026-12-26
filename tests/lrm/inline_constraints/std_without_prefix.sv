// Outside a class, randomize() without std:: is the scope randomize function (18.12).
module t;
  bit [15:0] a, b;
  int ret;

  initial begin
    ret = randomize(a, b) with { a == 100; b == a + 1; };
    $display("returned %0d: %0d %0d", ret, a, b);
  end
endmodule
