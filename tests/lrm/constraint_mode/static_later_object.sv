// Creating an object does not turn a static block on again.
class A;
  rand int x;
  static constraint s { x == 3; }
endclass

module top;
  A a, b;
  initial begin
    a = new;
    a.s.constraint_mode(0);
    b = new;
    $display("%0d %0d", a.s.constraint_mode(), b.s.constraint_mode());
    $finish;
  end
endmodule
