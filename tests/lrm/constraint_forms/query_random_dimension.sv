// A random dimension number of an array query in a constraint takes exactly the dimensions that
// give a value: the query of a number with no dimension is 'x (20.7), an error for that value
// only (18.3, 18.5.12).
module top;
  class C;
    bit [6:0] m[-2:0][4:3];
    rand bit [2:0] d;
    rand int size, left, right, low, high, step;
    constraint c {
      size == $size(m, d);
      left == $left(m, d);
      right == $right(m, d);
      low == $low(m, d);
      high == $high(m, d);
      step == $increment(m, d);
    }
  endclass
  class N;
    bit [7:0] v[5];
    rand int k;
    rand int size;
    constraint c { size == $size(v, k); }
  endclass
  class S;
    bit [7:0] m[2][3];
    int want = 8;
    rand bit [2:0] d;
    rand bit a[];
    rand int x;
    constraint state { want == $size(m, d); }
    constraint sized {
      a.size() inside {[1:4]};
      foreach (a[i]) a[i] == 0;
      x == $size(m, a.size());
    }
  endclass
  class T;
    bit [7:0] m[2][3];
    rand bit a[];
    rand int x;
    constraint c { x == $size(m, a.size()); x == 3; }
  endclass
  // What the type answers for every value reads none of them, whatever the operand holds.
  class U;
    int aa[2][][];
    rand bit y;
    rand bit [7:0] v;
    rand int left, low, step, dims;
    constraint c {
      left == $left(string'(v));
      low == $low(string'(v));
      step == $increment(string'(v));
      dims == $dimensions(aa[y]);
    }
  endclass
  C c = new;
  N n = new;
  U u = new;
  T t = new;
  S s = new;
  bit [3:1] seen_a;
  bit [2:0] seen_d;
  initial begin
    for (int i = 0; i < 100; i++) begin
      if (!c.randomize()) $display("fail");
      case (c.d)
        1: if (c.size == 3 && c.left == -2 && c.right == 0 && c.low == -2 && c.high == 0 && c.step == -1) seen_d[0] = 1;
           else $display("bad 1 %0d %0d %0d %0d %0d %0d", c.size, c.left, c.right, c.low, c.high, c.step);
        2: if (c.size == 2 && c.left == 4 && c.right == 3 && c.low == 3 && c.high == 4 && c.step == 1) seen_d[1] = 1;
           else $display("bad 2 %0d %0d %0d %0d %0d %0d", c.size, c.left, c.right, c.low, c.high, c.step);
        3: if (c.size == 7 && c.left == 6 && c.right == 0 && c.low == 0 && c.high == 6 && c.step == 1) seen_d[2] = 1;
           else $display("bad 3 %0d %0d %0d %0d %0d %0d", c.size, c.left, c.right, c.low, c.high, c.step);
        default: $display("bad d %0d", c.d);
      endcase
      if (!n.randomize() || !((n.k == 1 && n.size == 5) || (n.k == 2 && n.size == 8))) $display("bad k %0d %0d", n.k, n.size);
    end
    for (int i = 0; i < 100; i++) begin
      int expected[3] = '{2, 3, 8};
      if (!s.randomize() || s.d != 3 || s.a.size() < 1 || s.a.size() > 3 || s.x != expected[s.a.size() - 1])
        $display("bad s %0d %0d %0d", s.d, s.a.size(), s.x);
      else seen_a[s.a.size()] = 1;
    end
    if (!t.randomize() || t.a.size() != 2) $display("bad t %0d", t.a.size());
    if (!u.randomize() || u.left != 0 || u.low != 0 || u.step != -1 || u.dims != 3)
      $display("bad u %0d %0d %0d %0d", u.left, u.low, u.step, u.dims);
    $display("seen %b %b", seen_d, seen_a);
    if (!c.randomize() with { d == 4; }) $display("no dimension 4");
  end
endmodule
