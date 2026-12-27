// A constant index past the end of a fixed unpacked array parameter is an evaluation error (7.4.5,
// 18.5.12). randomize() returns 0 with a report, and y keeps 9.
module t;
  localparam bit [3:0] TAB[2] = '{1, 2};
  class C;
    rand bit [3:0] y;
    constraint c { TAB[5] == 0; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
