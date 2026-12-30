// The result is an int, so the subtraction is signed: 1 - 2 is -1. With an
// unsigned result it would be 4294967295.
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  initial begin
    a = new;
    $display("%0d", a.c.constraint_mode() - 2);
    $finish;
  end
endmodule
