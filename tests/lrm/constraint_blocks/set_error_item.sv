// A set of constraints is a constraint per item, not a conjunction: an error in one item is an error of the
// set even when another item is false (LRM 18.5.5, 18.5.12). A random guard makes the body hold or not, but
// an error in the body fails the call either way. A state guard that is false leaves its body out, so an error
// in it is not evaluated. Each pair below is one form with the body as a set and as separate items.
module t;
  class Q; int n; endclass

  class R1; rand bit r; rand bit [3:0] x; bit f; Q k; constraint c { r -> { f; k.n == x; } } endclass
  class R2; rand bit r; rand bit [3:0] x; bit f; Q k; constraint c { r -> f; r -> k.n == x; } endclass
  class I1; rand bit r; rand bit [3:0] x; bit f; Q k; constraint c { if (r) { f; k.n == x; } } endclass
  class I2; rand bit r; rand bit [3:0] x; bit f; Q k; constraint c { if (r) f; if (r) k.n == x; } endclass
  class E1; rand bit r; rand bit [3:0] x; bit f; Q k; constraint c { if (r) x == 1; else { f; k.n == x; } } endclass
  class E2; rand bit r; rand bit [3:0] x; bit f; Q k; constraint c { if (r) x == 1; if (!r) f; if (!r) k.n == x; } endclass

  class M1; rand bit [3:0] x; bit g = 0; bit f; Q k; constraint c { g -> { f; k.n == x; } } endclass
  class M2; rand bit [3:0] x; bit g = 0; bit f; Q k; constraint c { g -> f; g -> k.n == x; } endclass
  class M3; rand bit [3:0] x; bit g = 1; bit f; Q k; constraint c { if (g) x == 1; else { f; k.n == x; } } endclass
  class M4; rand bit [3:0] x; bit g = 0; bit f; Q k; constraint c { if (g) x == 1; else { f; k.n == x; } } endclass

  R1 r1 = new; R2 r2 = new; I1 i1 = new; I2 i2 = new; E1 e1 = new; E2 e2 = new;
  M1 m1 = new; M2 m2 = new; M3 m3 = new; M4 m4 = new;
  int ok;

  initial begin
    repeat (20) ok += r1.randomize(); $display("R1 %0d", ok); ok = 0;
    repeat (20) ok += r2.randomize(); $display("R2 %0d", ok); ok = 0;
    repeat (20) ok += i1.randomize(); $display("I1 %0d", ok); ok = 0;
    repeat (20) ok += i2.randomize(); $display("I2 %0d", ok); ok = 0;
    repeat (20) ok += e1.randomize(); $display("E1 %0d", ok); ok = 0;
    repeat (20) ok += e2.randomize(); $display("E2 %0d", ok); ok = 0;
    repeat (20) ok += m1.randomize(); $display("M1 %0d", ok); ok = 0;
    repeat (20) ok += m2.randomize(); $display("M2 %0d", ok); ok = 0;
    repeat (20) ok += m3.randomize(); $display("M3 %0d", ok); ok = 0;
    repeat (20) ok += m4.randomize(); $display("M4 %0d", ok); ok = 0;
  end
endmodule
