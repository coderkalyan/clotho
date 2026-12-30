// A packed structure is an integral variable, and is compared as a whole (18.5.4).
module t;
  typedef struct packed { bit hi, lo; } pair_t;

  class C;
    rand bit x;
    pair_t p, q;
    constraint u { unique {p, q}; }
  endclass

  C c;

  initial begin
    c = new;
    c.p.hi = 1;
    $display("returned %0d", c.randomize());
  end
endmodule
