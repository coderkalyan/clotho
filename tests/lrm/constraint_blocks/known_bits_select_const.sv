// A select of the known bits of a parameter is a value (11.5.1): P[3:0] is 0011, so y == 3 holds and
// the call returns 1. The x bits of P are not selected, so they are not an error (18.3).
module t;
  localparam logic [7:0] P = 8'bxxxx_0011;
  class C;
    rand bit [3:0] y;
    constraint c { y == P[3:0]; }
  endclass

  initial begin
    C c = new;
    int r;
    r = c.randomize();
    $display("%0d %0d", r, c.y);
  end
endmodule
