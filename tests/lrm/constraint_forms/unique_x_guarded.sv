// A false state guard eliminates a unique group, so that an x in a member generates no error
// (18.5.12).
module t;
  class C;
    rand logic [1:0] a;
    logic [1:0] s;
    bit on;
    constraint u { on -> unique {a, s}; }
  endclass

  C c;

  initial begin
    c = new;
    c.s = 'x;
    c.on = 0;
    $display("returned %0d", c.randomize());
  end
endmodule
