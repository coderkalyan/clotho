// An unpacked structure is neither a singular variable nor an array.
module t;
  typedef struct { bit hi, lo; } pair_t;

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
