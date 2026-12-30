class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }

  function void all_off();
    constraint_mode(0);
  endfunction
endclass

module top;
  A a, other;
  initial begin
    a = new;
    other = new;
    a.all_off();
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    $display("%0d %0d", other.c1.constraint_mode(), other.c2.constraint_mode());
    $finish;
  end
endmodule
