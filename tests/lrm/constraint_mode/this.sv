class A;
  rand int x, y;
  constraint c1 { x == 1; }
  constraint c2 { y == 2; }

  function void first_off();
    this.c1.constraint_mode(0);
  endfunction

  function void all_off();
    this.constraint_mode(0);
  endfunction
endclass

module top;
  A a;
  initial begin
    a = new;
    a.first_off();
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    a.all_off();
    $display("%0d %0d", a.c1.constraint_mode(), a.c2.constraint_mode());
    $finish;
  end
endmodule
