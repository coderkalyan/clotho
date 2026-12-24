// 12.7, Syntax 12-5: a step cannot be a nonblocking assignment.
module t;
  int x;

  initial begin
    for (x = 0; x < 3; x <= x + 1) $display("%0d", x);
  end
endmodule
