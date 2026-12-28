// The argument has type bit, so x is converted to 0 (off).
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  logic v;
  initial begin
    a = new;
    v = 1'bx;
    a.c.constraint_mode(v);
    $display("%0d", a.c.constraint_mode());
    $finish;
  end
endmodule
