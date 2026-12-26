// std::randomize() without arguments changes no variable. It returns 0 if one of its
// constraints is false and 1 otherwise, also if there are none (18.12).
module t;
  int a = 5;
  int b = 6;
  int ret;

  initial begin
    ret = std::randomize() with { a < b; b == 6; };
    $display("true: %0d, %0d %0d", ret, a, b);
    ret = std::randomize() with { a < b; b == 7; };
    $display("one false: %0d, %0d %0d", ret, a, b);
    ret = std::randomize();
    $display("no constraints: %0d, %0d %0d", ret, a, b);
  end
endmodule
