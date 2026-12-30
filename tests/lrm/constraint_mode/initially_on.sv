class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }
  static constraint s { x < 10; }
endclass

module top;
  A a;
  initial begin
    a = new;
    $display("%0d %0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode(),
             a.s.constraint_mode());
    $finish;
  end
endmodule
