// $countones of an element that holds x is an evaluation error (18.3, 18.5.12): the element is read.
// randomize() returns 0 with a report, and y keeps 9.
module t;
  localparam logic [3:0] XTAB[2] = '{4'd3, 4'bxxx1};
  class C;
    rand bit [3:0] y;
    constraint c { $countones(XTAB[1]) == 1; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
