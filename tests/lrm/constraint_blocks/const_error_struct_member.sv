// A member of a struct constant that holds x is an evaluation error, and the AND with 0 does not
// discard it (18.3, 18.5.12). randomize() returns 0 with a report, and y keeps 9.
module t;
  localparam struct { logic [3:0] f; } ST = '{4'bx011};
  class C;
    rand bit [3:0] y;
    constraint c { (ST.f & 0) == 0; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
