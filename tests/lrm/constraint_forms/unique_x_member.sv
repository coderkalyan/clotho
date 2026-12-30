// An x in a non-random member is illegal in a constraint, and does not count as a value that
// differs from every other (18.3, 18.5.4).
module t;
  class C;
    rand logic [1:0] a;
    logic [1:0] s;
    constraint u { unique {a, s}; }
  endclass

  C c;

  initial begin
    c = new;
    c.s = 'x;
    $display("returned %0d", c.randomize());
  end
endmodule
