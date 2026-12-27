// A part select from the index 2 of a 3-bit signed k reads bits 3 and 2 (11.5.1): x is 16'h0180, so
// those bits are 0, y == 0 holds, and the call returns 1.
module t;
  class C;
    rand bit [3:0] y;
    logic [15:0] x = 16'h0180;
    bit signed [2:0] k = 2;
    constraint c { y == x[k +: 2]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
