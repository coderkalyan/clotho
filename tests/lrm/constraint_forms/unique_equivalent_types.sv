// The members are of equivalent type, which need not be a matching one. A packed structure
// and vectors with different bounds qualify if their size, sign and states agree
// (18.5.4, 6.22.2).
module t;
  typedef struct packed { bit hi, lo; } pair_t;

  class C;
    rand pair_t p;
    rand bit [1:0] v;
    rand bit [1:2] w;
    constraint u { unique {p, v, w}; }
  endclass

  C c;
  bit bad;

  initial begin
    c = new;
    repeat (200) if (c.randomize() != 1 || c.p == c.v || c.p == c.w || c.v == c.w) bad = 1;
    $display("wrong: %0d", bad);
  end
endmodule
