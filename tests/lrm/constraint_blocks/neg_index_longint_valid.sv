// A longint index of 7 reads bit 7 (11.5.1): x is 8'h80, so y == 1 holds and the call returns 1.
module t;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h80;
    longint k = 7;
    constraint c { y == x[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
