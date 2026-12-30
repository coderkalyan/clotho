// A member of a packed structure is a part of a variable and not a variable.
module t;
  typedef struct packed { bit [1:0] f, g; } pair_t;

  class C;
    pair_t p;
    rand bit [1:0] b;
    constraint u { unique {p.f, b}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.p.f = 2;
    ok = c.randomize();
    $display("returned %0d, equal: %0d", ok, c.p.f == c.b);
  end
endmodule
