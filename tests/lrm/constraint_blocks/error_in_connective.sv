// 18.5.12: `||`, `&&`, a false left side of `->` and the arm of `?:` that is not selected discard an
// evaluation error wherever they stand, also where no operand is random. Each class is solved 20
// times, so that a constraint that is dropped, or an arm that is wrong, shows in the count.
class H;
  int v = 1;
endclass

class Guarded;
  rand bit [3:0] y;
  H h;
  bit t = 1;
  constraint c { if (((h.v == 1) || t) == 1'b1) y == 3; }
endclass

class InSet;
  rand bit [3:0] y;
  H h;
  bit t = 1;
  constraint c { y inside {[0 : ((h.v == 1) || t) ? 3 : 4]}; y > 2; }
endclass

class Concat;
  rand bit [3:0] y;
  H h;
  bit t = 1;
  constraint c { y == {3'b1, (t || (h.v == 1))}; }
endclass

class Arm;
  rand bit [3:0] y, z;
  H h;
  bit t = 1;
  constraint c { y == (((h.v == 1) || t) ? z : 4'd4); z == 3; }
endclass

class FalseImplication;
  rand bit [3:0] y;
  H h;
  bit t = 0;
  constraint c { ((t -> (h.v == 1)) == 1); y == 3; }
endclass

module t;
  Guarded g = new;
  InSet   s = new;
  Concat  e = new;
  Arm     a = new;
  FalseImplication f = new;
  int bad_g, bad_s, bad_e, bad_a, bad_f;

  initial begin
    repeat (20) begin
      if (g.randomize() != 1 || g.y != 3) bad_g++;
      if (s.randomize() != 1 || s.y != 3) bad_s++;
      if (e.randomize() != 1 || e.y != 3) bad_e++;
      if (a.randomize() != 1 || a.y != 3) bad_a++;
      if (f.randomize() != 1 || f.y != 3) bad_f++;
    end
    $display("guarded bad %0d", bad_g);
    $display("in set bad %0d", bad_s);
    $display("concatenation bad %0d", bad_e);
    $display("arm bad %0d", bad_a);
    $display("false implication bad %0d", bad_f);
  end
endmodule
