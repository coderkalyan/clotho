// An evaluation error under a guard that is true fails the call, whatever the body is (LRM 18.5.12).
// Here the guard is true and the body reads a null handle, so each call returns 0 and y keeps its value.
module t;
  class H;
    int v = 1;
  endclass

  class IfGuard;
    rand bit [3:0] y;
    H d;
    bit t = 1;
    constraint c { if (t) y == d.v; }
  endclass

  class Implication;
    rand bit [3:0] y;
    H d;
    bit t = 1;
    constraint c { t -> y == d.v; }
  endclass

  IfGuard a = new;
  Implication b = new;
  int ok;

  initial begin
    a.y = 5;
    ok = a.randomize();
    $display("if returned %0d: %0d", ok, a.y);
    b.y = 5;
    ok = b.randomize();
    $display("implication returned %0d: %0d", ok, b.y);
  end
endmodule
