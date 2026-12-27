// $countones reads the value of its argument, a division by constant zero, which is an evaluation
// error (11.4.3, 18.5.12). randomize() returns 0 with a report, and y keeps 9.
module t;
  localparam int ZERO = 0;
  class C;
    rand bit [3:0] y;
    constraint c { $countones(5 / ZERO) == 0; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
