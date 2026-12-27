// With s == 0 the arm w is chosen, and it holds x: an evaluation error (18.3, 18.5.12). randomize()
// returns 0, and y keeps 9.
module t;
  class C;
    rand int y;
    int s;
    logic [3:0] w;
    constraint k { y == (s ? 1 : w); }
  endclass

  initial begin
    C c = new;
    int r;
    c.s = 0;
    c.w = 4'bxxxx;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
