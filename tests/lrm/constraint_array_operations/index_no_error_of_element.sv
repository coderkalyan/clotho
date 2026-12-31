// An error that is written per element and that no element reaches is none: beside a FALSE
// operand of `&&` (18.5.12), and in the `with` clause of a reduction over an empty row
// (18.5.7.2, 7.12.3).
module t;
  class Guarded;
    bit [3:0] s[4] = '{1, 2, 3, 4};
    bit [3:0] m[2][2] = '{'{1, 2}, '{3, 4}};
    int k = 7;
    rand bit y;
    rand bit [3:0] x;
    constraint c { x == m[y].sum() with (k < 4 && s[k] == 0 ? 4'd0 : k < 4 ? s[k] : item); }
  endclass

  class False;
    bit [3:0] s[4] = '{1, 2, 3, 4};
    int m[2][2] = '{'{1, 2}, '{3, 4}};
    int k = 7;
    rand bit y;
    rand bit [3:0] x;
    constraint c { x == m[y].sum() with (4'(item > 100 && s[k] == 1)); }
  endclass

  class Empty;
    bit [3:0] s[4] = '{1, 2, 3, 4};
    bit [3:0] e[2][];
    int k = 7;
    rand bit y;
    rand bit [3:0] x;
    constraint c { x == e[y].sum() with (item + s[k]); }
  endclass

  class Selected;
    int m[2][];
    int z = 0;
    rand bit y;
    constraint c { m[y].sum() with (item + 1 / z) == 0; }
  endclass

  Guarded g = new;
  False f = new;
  Empty e = new;
  Selected s = new;
  int good[4];

  initial begin
    s.m[1] = '{5};
    repeat (40) begin
      if (g.randomize() && g.x == (g.y ? 7 : 3)) good[0]++;
      if (f.randomize() && f.x == 0) good[1]++;
      if (e.randomize() && e.x == 0) good[2]++;
      if (s.randomize() && s.y == 0) good[3]++;
    end
    $display("%0d %0d %0d %0d", good[0], good[1], good[2], good[3]);
  end
endmodule
