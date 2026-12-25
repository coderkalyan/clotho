// constraint_mode() without a constraint name applies to the inherited constraints too, and
// each of them can then be turned on by name (18.9).
module t;
  class B;
    rand bit [7:0] x, y;
    constraint inherited { x == 100; }
  endclass

  class D extends B;
    constraint own { y == 200; }
  endclass

  D d;
  int ret;

  initial begin
    d = new;
    d.constraint_mode(0);
    $display("all off: %0d %0d", d.inherited.constraint_mode(), d.own.constraint_mode());
    d.inherited.constraint_mode(1);
    $display("one on: %0d %0d", d.inherited.constraint_mode(), d.own.constraint_mode());
    ret = d.randomize();
    $display("returned %0d: x=%0d", ret, d.x);
  end
endmodule
