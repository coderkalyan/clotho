// A static constraint that replaces an inherited one is a different constraint with its own
// mode (18.5.10, 18.5.2).
module t;
  class B;
    rand bit [7:0] x;
    static constraint c { x == 100; }
  endclass

  class D extends B;
    static constraint c { x == 200; }
  endclass

  B b;
  D d;
  int ret;

  initial begin
    b = new;
    d = new;
    d.c.constraint_mode(0);
    $display("derived mode %0d", d.c.constraint_mode());
    $display("base mode %0d", b.c.constraint_mode());
    ret = b.randomize();
    $display("base returned %0d: %0d", ret, b.x);
  end
endmodule
