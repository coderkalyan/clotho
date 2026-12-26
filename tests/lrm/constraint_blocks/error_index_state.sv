// An index outside a state array is an evaluation error (18.5.12). A connective that its other
// side decides discards it: `&&` with a false side, `||` with a true side. Unmasked, the error
// fails randomize() with a report and changes nothing.
class MaskedAnd;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { (k < 2 && a[k]) == 0; y == 3; }
endclass

class MaskedOr;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { (k >= 2 || a[k]) == 1; y == 3; }
endclass

class Unmasked;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { a[k] == 1; }
endclass

module t;
  MaskedAnd m1 = new;
  MaskedOr  m2 = new;
  Unmasked  u  = new;
  int ok;

  initial begin
    ok = m1.randomize();
    $display("masked and %0d y=%0d", ok, m1.y);
    ok = m2.randomize();
    $display("masked or %0d y=%0d", ok, m2.y);
    u.y = 7;
    ok = u.randomize();
    $display("unmasked %0d y=%0d", ok, u.y);
  end
endmodule
