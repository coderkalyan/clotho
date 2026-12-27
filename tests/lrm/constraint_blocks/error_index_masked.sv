// An index outside a state array, or with x bits, is an evaluation error (18.5.12, 7.4.5). A
// connective that its other side decides discards it: `&&` with a false side, `||` with a true
// side, in either order. Masked, the constraint holds and the call changes nothing else.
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

// The deciding operand comes second.
class MaskedAndLater;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { (a[k] && k < 2) == 0; y == 3; }
endclass

class XMaskedAnd;
  rand bit [3:0] y;
  bit s = 0;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { (s && a[k]) == 0; y == 3; }
endclass

class XMaskedOr;
  rand bit [3:0] y;
  bit s = 0;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { (!s || a[k]) == 1; y == 3; }
endclass

module t;
  MaskedAnd    m1 = new;
  MaskedOr     m2 = new;
  MaskedAndLater m3 = new;
  XMaskedAnd   x1 = new;
  XMaskedOr    x2 = new;
  int ok;

  initial begin
    ok = m1.randomize();
    $display("masked and %0d y=%0d", ok, m1.y);
    ok = m2.randomize();
    $display("masked or %0d y=%0d", ok, m2.y);
    ok = m3.randomize();
    $display("masked and later %0d y=%0d", ok, m3.y);
    ok = x1.randomize();
    $display("x masked and %0d y=%0d", ok, x1.y);
    ok = x2.randomize();
    $display("x masked or %0d y=%0d", ok, x2.y);
  end
endmodule
