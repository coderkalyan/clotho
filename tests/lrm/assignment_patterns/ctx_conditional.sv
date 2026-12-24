// 10.8: the second and third operands of a conditional on the right-hand side can be patterns,
// also when the whole expression is in parentheses.
module top;
  struct { int x; int y; } s;
  initial begin
    for (int c = 1; c >= 0; c--) begin
      s = ((c == 1) ? '{1, 2} : '{y:3, x:4});
      $display("%0d %0d", s.x, s.y);
    end
  end
endmodule
