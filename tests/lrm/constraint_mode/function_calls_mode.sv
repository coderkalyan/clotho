// A function may call constraint_mode (LRM 18.9); here no constraint calls it.
class A;
  rand int x;
  constraint c { x == 3; }
  function int off(); this.c.constraint_mode(0); return 1; endfunction constraint d { x < 10; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    ok = a.off();
    $display("%0d %0d", ok, a.c.constraint_mode());
    $finish;
  end
endmodule
