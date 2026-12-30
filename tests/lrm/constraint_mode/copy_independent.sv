// After the copy, c1 changes only in the copy and c2 only in the source.
class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }
endclass

module top;
  A a, b;
  initial begin
    a = new;
    b = new a;
    b.c1.constraint_mode(0);
    a.c2.constraint_mode(0);
    $display("source: %0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    $display("copy: %0d %0d", b.c1.constraint_mode(), b.c2.constraint_mode());
    $finish;
  end
endmodule
