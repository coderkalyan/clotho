// The second call fails because n is 0 and y < 0 contradicts c2. Neither a
// successful nor a failed call changes the modes. If c1 were on, x == n would
// contradict it in the first and third calls.
class A;
  rand int x, y;
  int n;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }
  constraint e { x == n; y < n; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.c1.constraint_mode(0);
    a.n = 5;
    ok = a.randomize();
    $display("ok=%0d modes=%0d %0d", ok, a.c1.constraint_mode(), a.c2.constraint_mode());
    a.n = 0;
    ok = a.randomize();
    $display("ok=%0d modes=%0d %0d", ok, a.c1.constraint_mode(), a.c2.constraint_mode());
    a.n = 7;
    ok = a.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, a.x, a.y);
    $finish;
  end
endmodule
