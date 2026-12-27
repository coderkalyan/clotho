// A division by a constant zero is x (11.4.3), an evaluation error in the constraint (18.5.12), and
// the AND with 0 does not discard it (18.3). randomize() returns 0 with a report, and y keeps 9.
module t;
  localparam int ZERO = 0;
  class C;
    rand bit [3:0] y;
    constraint c { ((5 / ZERO) & 0) == 0; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
