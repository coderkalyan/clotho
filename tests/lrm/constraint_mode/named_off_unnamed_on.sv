class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.c1.constraint_mode(0);
    a.constraint_mode(1);
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, a.x, a.y);
    $finish;
  end
endmodule
