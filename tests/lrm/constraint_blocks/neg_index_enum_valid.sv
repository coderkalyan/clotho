// The signed enum value POS is 2, a valid index (11.5.1): x is 8'h04, so bit 2 is 1, y == 1 holds, and
// the call returns 1.
module t;
  typedef enum logic signed [2:0] { NEG = 3'sb111, POS = 3'sb010 } E;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h04;
    E e = POS;
    constraint c { y == x[e]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
