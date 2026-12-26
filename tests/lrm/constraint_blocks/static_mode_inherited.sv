// An inherited static constraint is the same constraint in base and derived objects, so its
// mode is shared between them (18.5.10, 18.5.2).
module t;
  class B;
    rand bit [7:0] x;
    static constraint c { x == 100; }
  endclass

  class D extends B;
  endclass

  B b;
  D d;

  initial begin
    b = new;
    d = new;
    d.c.constraint_mode(0);
    $display("base after derived off: %0d", b.c.constraint_mode());
    b.c.constraint_mode(1);
    $display("derived after base on: %0d", d.c.constraint_mode());
  end
endmodule
