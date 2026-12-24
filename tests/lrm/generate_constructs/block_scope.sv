// 27.3, 23.9: a block's own declaration hides the enclosing one; other enclosing names are visible.
module top;
  int x = 1;
  int y = 2;
  if (1) begin : g
    int x = 3;
    initial #1 $display("%0d %0d", x, y);
  end
  initial #2 $display("%0d %0d", x, g.x);
endmodule
