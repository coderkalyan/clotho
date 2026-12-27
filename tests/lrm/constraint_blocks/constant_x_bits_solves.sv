// $bits gives the size of its argument (20.6.2), which does not read the value of P. The size of
// P is 4, so y == 4 holds and the call returns 1.
module t;
  localparam logic [3:0] P = 4'bx;
  class C;
    rand int y;
    constraint k { y == $bits(P); }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
