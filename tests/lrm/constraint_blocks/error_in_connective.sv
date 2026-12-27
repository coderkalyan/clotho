// 18.5.12: `||`, `&&`, a false left side of `->` and the arm of `?:` that is not selected
// discard an evaluation error wherever they stand, also where no operand is random. The
// condition of `?:` must have a value.
class H;
  int v = 1;
endclass

class Equal;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { ((h.v == 1) || t) == 1; y == 3; }
endclass

class Plain;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { (h.v == 1) || t; y == 3; }
endclass

class Guarded;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { if (((h.v == 1) || t) == 1'b1) y == 3; }
endclass

class InSet;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { y inside {[0 : ((h.v == 1) || t) ? 3 : 4]}; y == 3; }
endclass

class Concat;
  rand bit [3:0] y; H h; bit t = 1;
  constraint c { y == {3'b1, (t || (h.v == 1))}; }
endclass

class Arm;
  rand bit [3:0] y, z; H h; bit t = 1;
  constraint c { y == (((h.v == 1) || t) ? z : 4'd4); z == 3; }
endclass

class NoCondition;
  rand bit [3:0] y; logic s = 1'bx;
  constraint c { y == (s ? 4'd3 : 4'd3); }
endclass

class NoConditionRandomArms;
  rand bit [3:0] y, z; logic s = 1'bx;
  constraint c { y == (s ? z : z); z == 3; }
endclass

module t;
  Equal a = new;
  Plain b = new;
  Guarded c = new;
  InSet d = new;
  Concat e = new;
  Arm f = new;
  NoCondition g = new;
  NoConditionRandomArms i = new;
  int ok;

  initial begin
    ok = a.randomize();
    $display("equal %0d y=%0d", ok, a.y);
    ok = b.randomize();
    $display("plain %0d y=%0d", ok, b.y);
    ok = c.randomize();
    $display("guarded %0d y=%0d", ok, c.y);
    ok = d.randomize();
    $display("in set %0d y=%0d", ok, d.y);
    ok = e.randomize();
    $display("concatenation %0d y=%0d", ok, e.y);
    ok = f.randomize();
    $display("arm %0d y=%0d", ok, f.y);
    ok = g.randomize();
    $display("no condition %0d", ok);
    ok = i.randomize();
    $display("no condition, random arms %0d", ok);
  end
endmodule
