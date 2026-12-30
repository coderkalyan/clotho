// c1 and c2 contradict each other. After the last call only c2 is on.
class A;
  rand int x;
  constraint c1 { x == 1; }
  constraint c2 { x == 2; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.constraint_mode(0);
    a.c2.constraint_mode(1);
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    ok = a.randomize();
    $display("ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
