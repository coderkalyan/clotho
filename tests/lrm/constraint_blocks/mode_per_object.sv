// The mode of a constraint that is not static belongs to one object (18.9, 18.5.10).
module t;
  class C;
    rand bit [7:0] x;
    constraint c { x == 200; }
  endclass

  C a, b, later;
  int ret;

  initial begin
    a = new;
    b = new;
    a.c.constraint_mode(0);
    later = new;
    $display("modes: %0d %0d %0d", a.c.constraint_mode(), b.c.constraint_mode(),
             later.c.constraint_mode());
    ret = b.randomize();
    $display("other object returned %0d: %0d", ret, b.x);
  end
endmodule
