// A remainder by zero gives x (11.4.3), which is an evaluation error in the constraint (18.5.12).
// randomize() returns 0, and y keeps 9.
module t;
  class C;
    rand int y;
    int d;
    constraint k { y == 8 % d; }
  endclass

  initial begin
    C c = new;
    int r;
    c.d = 0;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
