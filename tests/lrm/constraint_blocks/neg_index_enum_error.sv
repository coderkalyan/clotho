// An index of a signed enum with the value -1 is a negative index, out of range (11.5.1, 18.5.12).
// randomize() returns 0 with a report, and y keeps 9.
module t;
  typedef enum logic signed [2:0] { NEG = 3'sb111, POS = 3'sb010 } E;
  class C;
    rand bit [3:0] y;
    logic [7:0] x = 8'h80;
    E e = NEG;
    constraint c { y == x[e]; }
  endclass

  initial begin
    C c = new;
    int r;
    c.y = 9;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
