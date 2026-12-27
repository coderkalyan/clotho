// The conditional operator evaluates only the arm it chooses (11.4.11). With 1 as the condition the
// second arm, which indexes past the end of TAB, is not evaluated, so the call returns 1 and y == 1.
module t;
  localparam bit [3:0] TAB[2] = '{1, 2};
  class C;
    rand bit [3:0] y;
    constraint c { y == (1 ? 1 : TAB[5]); }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
