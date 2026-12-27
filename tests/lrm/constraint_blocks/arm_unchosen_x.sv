// The conditional operator returns the value of the arm its condition selects, and the other arm
// is not evaluated (11.4.11). With s == 1 the arm 1 is chosen, so the x in w is not read: the call
// returns 1 and y == 1.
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
    c.s = 1;
    c.w = 4'bxxxx;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
