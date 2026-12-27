// Integer division truncates toward zero (11.4.3); with d == 2, 8 / d is 4, so y == 4 and the call
// returns 1.
module t;
  class C;
    rand int y;
    int d;
    constraint k { y == 8 / d; }
  endclass

  initial begin
    C c = new;
    int r;
    c.d = 2;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
