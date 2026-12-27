// A bit select with the index 3 of a 3-bit signed k reads bit 3 (11.5.1): x is 8'h08, so bit 3 is 1,
// y == 1 holds, and the call returns 1.
module t;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h08;
    bit signed [2:0] k = 3;
    constraint c { y == x[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
