// Block d contradicts block c, so the call succeeds only while c is off.
class A;
  rand int x;
  constraint c { x == 3; }
  constraint d { x == 5; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    ok = a.randomize();
    $display("on: ok=%0d", ok);
    a.c.constraint_mode(0);
    ok = a.randomize();
    $display("off: ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
