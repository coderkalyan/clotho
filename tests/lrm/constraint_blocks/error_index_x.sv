// An index with x bits is an invalid index (7.4.5, 7.8.6). Masked by a connective that its other
// side decides, it changes nothing. Unmasked, the constraint is not satisfied: randomize() returns
// 0 and changes nothing. The report is allowed, not required, because 7.4.5 makes an invalid read
// return x, and an x result need not be an evaluation error in 18.5.12.
class MaskedAnd;
  rand bit [3:0] y;
  bit s = 0;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { (s && a[k]) == 0; y == 3; }
endclass

class MaskedOr;
  rand bit [3:0] y;
  bit s = 0;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { (!s || a[k]) == 1; y == 3; }
endclass

class Unmasked;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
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
