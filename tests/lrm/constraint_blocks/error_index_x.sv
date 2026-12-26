// An index with x bits is an invalid index (7.4.5). Masked by a connective that its other side
// decides, it changes nothing. Unmasked, it is an evaluation error (18.3, 18.5.12): randomize()
// returns 0, changes nothing and reports.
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

// A read of 0 would satisfy this; the error makes the call fail.
class UnmaskedZero;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { a[k] == 0; }
endclass

module t;
  MaskedAnd    m1 = new;
  MaskedOr     m2 = new;
  Unmasked     u  = new;
  UnmaskedZero z  = new;
  int ok;

  initial begin
    ok = m1.randomize();
    $display("masked and %0d y=%0d", ok, m1.y);
    ok = m2.randomize();
    $display("masked or %0d y=%0d", ok, m2.y);
    u.y = 7;
    ok = u.randomize();
    $display("unmasked %0d y=%0d", ok, u.y);
    z.y = 7;
    ok = z.randomize();
    $display("unmasked zero %0d y=%0d", ok, z.y);
  end
endmodule
