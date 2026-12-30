// A's constraint s is pure static, and D implements it. A handle of type A names the block its object has, so
// h.s.constraint_mode(0) acts on D's block; D::s names the same one-mode block; E extends D without declaring s, so
// super.s in E is D's block. All three are legal (LRM 8.15, 8.23, 18.5.10).
virtual class A;
  rand int x;
  pure static constraint s;
endclass

class D extends A;
  static constraint s { x == 2; }
  constraint t { x != 2; }

  function void off();
    s.constraint_mode(0);
  endfunction
endclass

class E extends D;
  function void super_off();
    super.s.constraint_mode(0);
  endfunction
endclass

module top;
  D d1 = new, d2 = new;
  E e = new;
  A h;
  int ok;
  initial begin
    d1.off();
    ok = d2.randomize();
    $display("%0d %0d", ok, d2.s.constraint_mode());
    h = d1;
    h.s.constraint_mode(1);
    $display("%0d", d1.s.constraint_mode());
    e.super_off();
    $display("%0d", d1.s.constraint_mode());
    D::s.constraint_mode(1);
    $display("%0d", d2.s.constraint_mode());
    $finish;
  end
endmodule
