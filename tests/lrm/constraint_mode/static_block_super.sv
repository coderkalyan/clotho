// `super.s` names the block of the base class A (LRM 8.15, 18.5.10): it is turned off for every A
// object, and D's block stays on for a D object. A object: s is off, na holds, so randomize() succeeds.
// D object: s and nd contradict, so randomize() fails.
class A; rand int x; static constraint s { x == 1; } constraint na { x != 1; } endclass
class D extends A;
  static constraint s { x == 2; }
  constraint nd { x != 2; }
  function void base_off();
    super.s.constraint_mode(0);
  endfunction
endclass

module top;
  A base;
  D d;
  int ok;
  initial begin
    base = new;
    d = new;
    d.base_off();
    $display("%0d %0d", base.s.constraint_mode(), d.s.constraint_mode());
    ok = base.randomize();
    $display("%0d", ok);
    ok = d.randomize();
    $display("%0d", ok);
    $finish;
  end
endmodule
