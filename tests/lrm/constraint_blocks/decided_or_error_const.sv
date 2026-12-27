// A true disjunct decides `||` (Figure 18-3), so an error in the other disjunct does not fail the
// constraint: the call returns 1 and y == 2.
module t;
  localparam bit [3:0] TAB[2] = '{1, 2};
  class C;
    rand bit [3:0] y;
    constraint c { (1 || TAB[5] == 0) && y == 2; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
