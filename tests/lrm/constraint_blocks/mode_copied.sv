// A shallow copy of an object takes over the modes of its constraints, which are then
// independent (8.12, 18.9).
module t;
  class C;
    rand bit [7:0] x;
    constraint c { x == 200; }
  endclass

  C a, b;

  initial begin
    a = new;
    a.c.constraint_mode(0);
    b = new a;
    $display("copy: %0d", b.c.constraint_mode());
    a.c.constraint_mode(1);
    $display("original on: %0d %0d", a.c.constraint_mode(), b.c.constraint_mode());
  end
endmodule
