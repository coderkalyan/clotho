// An index outside a state array, or with x bits, that no connective discards is an evaluation
// error (18.5.12, 7.4.5): randomize() returns 0, changes nothing and reports. The reads of 0 in
// the last two classes would satisfy `== 0`; the error makes the call fail all the same.
class Unmasked;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { a[k] == 1; }
endclass

class UnmaskedZero;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  int k = 5;
  constraint c { a[k] == 0; }
endclass

class XUnmasked;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { a[k] == 1; }
endclass

class XUnmaskedZero;
  rand bit [3:0] y;
  bit a[2] = '{1, 1};
  logic [1:0] k = 2'bx0;
  constraint c { a[k] == 0; }
endclass

module t;
  Unmasked     u  = new;
  UnmaskedZero z  = new;
  XUnmasked    x1 = new;
  XUnmaskedZero x2 = new;
  int ok;

  initial begin
    u.y = 7;
    ok = u.randomize();
    $display("unmasked %0d y=%0d", ok, u.y);
    z.y = 7;
    ok = z.randomize();
    $display("unmasked zero %0d y=%0d", ok, z.y);
    x1.y = 7;
    ok = x1.randomize();
    $display("x unmasked %0d y=%0d", ok, x1.y);
    x2.y = 7;
    ok = x2.randomize();
    $display("x unmasked zero %0d y=%0d", ok, x2.y);
  end
endmodule
