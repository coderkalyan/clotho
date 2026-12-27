// An element of a packed array parameter whose bits are known is a value (11.5.1): PT[0] is 0011, so
// the call returns 1 with y == 3.
module t;
  localparam logic [1:0][3:0] PT = 8'bxxxx_0011;
  class C;
    rand bit [3:0] y;
    constraint c { y == PT[0]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
