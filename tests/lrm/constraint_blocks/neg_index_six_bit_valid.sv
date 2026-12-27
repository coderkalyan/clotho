// A 6-bit signed index of 5 into a 64-bit vector reads bit 5 (11.5.1): w is 64'h20, so y == 1 holds
// and the call returns 1.
module t;
  class C;
    rand bit [3:0] y;
    logic [63:0] w = 64'h20;
    bit signed [5:0] k = 5;
    constraint c { y == w[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
