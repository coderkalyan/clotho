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
    ok = a.constraint_mode();
    $display("%0d", ok);
    $finish;
  end
endmodule
