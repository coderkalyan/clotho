// c1 and c2 contradict each other. When both are on again the call fails and x
// keeps its previous value (18.6.3).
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
    a.c1.constraint_mode(0);
    ok = a.randomize();
    $display("c2 only: ok=%0d x=%0d", ok, a.x);
    a.c1.constraint_mode(1);
    a.c2.constraint_mode(0);
    ok = a.randomize();
    $display("c1 only: ok=%0d x=%0d", ok, a.x);
    a.c2.constraint_mode(1);
    ok = a.randomize();
    $display("both: ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
