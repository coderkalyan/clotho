// A power is exact in 64 bits, for a constant and for a random exponent. 3 ** 40 needs all 64
// bits, more than a double holds exactly (11.4.3, 11.6.1).
module t;
  class C;
    rand bit [63:0] y, z;
    rand bit [5:0] e;
    constraint exponent { e == 40; }
    constraint by_constant { y == 64'd3 ** 40; }
    constraint by_random { z == 64'd3 ** e; }
  endclass

  C c;

  initial begin
    c = new;
    $display("returned %0d", c.randomize());
    $display("constant exponent: %0d", c.y);
    $display("random exponent: %0d", c.z);
  end
endmodule
