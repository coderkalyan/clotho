// `__LINE__ counts input lines (22.13), so the newlines in the expansion of a
// macro do not change it for the lines that follow.
`define SET \
  a = 1; \
  b = 2; \
  c = 3;
module t;
  int a, b, c;
  initial begin
    `SET
    $display("%0d %0d", a + b + c, `__LINE__);
  end
endmodule
