// A part select from a negative index is out of range (11.5.1), an evaluation error (18.5.12): the
// bits -1 and 0 of x do not exist. With the bits 8 and 7 set, the unsigned reading of -1 would select
// them, and that is not the LRM's reading. randomize() returns 0 with a report, and y keeps 9.
module t;
  class C;
    rand bit [3:0] y;
    logic [15:0] x = 16'h0180;
    bit signed [2:0] k = -1;
    constraint c { y == x[k +: 2]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
