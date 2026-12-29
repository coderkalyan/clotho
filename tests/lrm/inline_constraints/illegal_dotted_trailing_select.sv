// A dotted name ends at its last identifier: a select after it is not part of the name. The
// object's cfg.v resolves, so a real that cannot be sliced is an error, whatever the caller
// has of that name (18.7, 23.6).
module t;
  class A;
    real v;
  endclass
  class B;
    bit [7:0] v;
  endclass
  class C;
    rand int x;
    A cfg;
  endclass

  C c;
  B cfg;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == cfg.v[3:0]; });
  end
endmodule
