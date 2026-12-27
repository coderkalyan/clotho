// A bit select with a negative index is out of range (11.5.1), an evaluation error (18.5.12): the
// index -1 of a 3-bit signed k is not bit 7, even though its unsigned reading is 7. randomize() returns
// 0 with a report, and y keeps 9.
module t;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h80;
    bit signed [2:0] k = -1;
    constraint c { y == x[k]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
