// randomize(null) assigns nothing and only checks the constraints (18.11.1).
class A;
  rand int x;
  constraint c { x < 10; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    a.x = 20;
    ok = a.randomize(null);
    $display("on: ok=%0d x=%0d", ok, a.x);
    a.c.constraint_mode(0);
    ok = a.randomize(null);
    $display("off: ok=%0d x=%0d", ok, a.x);
    $finish;
  end
endmodule
