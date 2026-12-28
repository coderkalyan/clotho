// A constraint block is a class member, so a method can omit "this" before its
// name.
class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }

  function int first_off();
    c1.constraint_mode(0);
    return c1.constraint_mode();
  endfunction
endclass

module top;
  A a, other;
  int mode;
  initial begin
    a = new;
    other = new;
    mode = a.first_off();
    $display("%0d %0d %0d", mode, a.c1.constraint_mode(), a.c2.constraint_mode());
    $display("%0d", other.c1.constraint_mode());
    $finish;
  end
endmodule
