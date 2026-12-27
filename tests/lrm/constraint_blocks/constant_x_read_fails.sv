// A parameter that holds x is read by the constraint, so the constraint reads an x value (18.3):
// an evaluation error (18.5.12). randomize() returns 0, and y keeps 9.
module t;
  localparam logic [3:0] P = 4'bx;
  class C;
    rand int y;
    constraint k { y == P; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
