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

// A read of 0 would satisfy this; the error makes the call fail.
class UnmaskedZero;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { a[k] == 0; }
endclass

// The deciding operand comes second.
class MaskedAndLater;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { (a[k] && k < 2) == 0; y == 3; }
endclass

module t;
  MaskedAnd   m1 = new;
  MaskedOr    m2 = new;
  Unmasked    u  = new;
  UnmaskedZero z = new;
  MaskedAndLater l = new;
  int ok;

  initial begin
    ok = m1.randomize();
    $display("masked and %0d y=%0d", ok, m1.y);
    ok = m2.randomize();
    $display("masked or %0d y=%0d", ok, m2.y);
    ok = l.randomize();
    $display("masked and later %0d y=%0d", ok, l.y);
    u.y = 7;
    ok = u.randomize();
    $display("unmasked %0d y=%0d", ok, u.y);
    z.y = 7;
    ok = z.randomize();
    $display("unmasked zero %0d y=%0d", ok, z.y);
  end
endmodule
