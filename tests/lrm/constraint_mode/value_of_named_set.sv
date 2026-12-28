class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    ok = 0;
    ok = a.c.constraint_mode(0);
    $display("%0d", ok);
    $finish;
  end
endmodule
