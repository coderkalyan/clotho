// A's constraint s is pure static, and D implements it. A pure block has no block of its own, static or not, so
// super.s.constraint_mode(0) in a method of D names no block: illegal (LRM 8.15, 18.5.10).
virtual class A;
  rand int x;
  pure static constraint s;
endclass

class D extends A;
  static constraint s { x == 2; }

  function void super_off();
    super.s.constraint_mode(0);
  endfunction
endclass

module top;
  D a;
  initial begin
    a = new;
    a.super_off();
    $finish;
  end
endmodule
