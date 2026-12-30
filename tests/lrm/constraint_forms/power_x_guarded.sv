// A false state guard eliminates a constraint, so that neither an x operand of a power nor 0
// to a negative power generates an error (18.5.12).
module t;
  class C;
    rand int y;
    integer e;
    int zero, negative;
    bit on;
    constraint x_operand { on -> y == 2 ** e; }
    constraint x_result { if (on) y == zero ** negative; }
  endclass

  C c;

  initial begin
    c = new;
    c.e = 'x;
    c.zero = 0;
    c.negative = -1;
    c.on = 0;
    $display("returned %0d", c.randomize());
  end
endmodule
