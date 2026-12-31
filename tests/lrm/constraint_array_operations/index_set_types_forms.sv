// What a random index selects, on the left of `inside` over members of a signed and of an
// unsigned type, or as a bound of a range (11.4.13, 11.8.1): a member of an object, a row under a
// reduction or `size()`, and a packed element. A signed value is zero-extended beside an unsigned
// member and sign-extended beside a signed one.
module t;
  class Item;
    byte x;
    function new(byte to); x = to; endfunction
  endclass

  class Select;
    rand bit [1:0] y[2];
    byte s[4] = '{-1, 2, 3, 4};
    bit [15:0] u = 100;
    shortint i = -1;
    constraint c { foreach (y[k]) s[y[k]] inside {u, i}; }
  endclass

  class None;
    rand bit [1:0] y;
    rand bit t[2];
    byte s[4] = '{-1, 2, 3, 4};
    shortint i = 100;
    bit [15:0] u = 16'hffff;
    constraint c { foreach (t[k]) t[k] == (s[y] inside {i, u}); }
  endclass

  class Implied;
    rand bit [1:0] y;
    rand bit t[2];
    byte s[4] = '{-1, 2, 3, 4};
    shortint i = 100;
    bit [15:0] u = 16'hffff;
    constraint c { foreach (t[k]) t[k] -> (s[y] inside {i, u}); }
  endclass

  class Member;
    rand bit [1:0] y[2];
    Item h[4];
    bit [15:0] u = 100;
    shortint i = -1;
    constraint c { foreach (y[k]) h[y[k]].x inside {u, i}; }
  endclass

  class Sum;
    rand bit [1:0] y[2];
    byte m[4][2] = '{'{-1, 0}, '{1, 1}, '{50, 50}, '{3, 4}};
    bit [15:0] u = 100;
    shortint i = -1;
    constraint c { foreach (y[k]) m[y[k]].sum() inside {u, i}; }
  endclass

  class Count;
    rand bit [1:0] y[2];
    int m[4][];
    constraint c { foreach (y[k]) m[y[k]].size() inside {8'd1, 3}; }
  endclass

  class Packed;
    rand bit [1:0] y[2];
    bit [1:0][3:0] a[4] = '{8'h0f, 8'h21, 8'h05, 8'h02};
    int j = 0;
    constraint c { foreach (y[k]) a[y[k]][j] inside {8'd15, 1}; }
  endclass

  class Low;
    rand bit [1:0] y;
    rand bit t[2];
    rand bit [15:0] x;
    byte s[4] = '{-1, 5, 40, 60};
    constraint c { foreach (t[k]) x inside {[s[y]:16'd50]}; }
  endclass

  Select a = new;
  None b = new;
  Implied d = new;
  Member e = new;
  Sum f = new;
  Count g = new;
  Packed h = new;
  Low l = new;
  bit [3:0] seen_a, seen_e, seen_f, seen_g, seen_h, seen_l;
  int failed, wrong;

  initial begin
    e.h[0] = new(-1);
    e.h[1] = new(2);
    e.h[2] = new(100);
    e.h[3] = new(3);
    g.m[0] = new[1];
    g.m[1] = new[2];
    g.m[2] = new[3];
    repeat (100) begin
      if (!a.randomize() || !b.randomize() || !d.randomize() || !e.randomize() || !f.randomize() ||
          !g.randomize() || !h.randomize() || !l.randomize())
        failed++;
      else begin
        foreach (a.y[k]) begin
          seen_a[a.y[k]] = 1;
          seen_e[e.y[k]] = 1;
          seen_f[f.y[k]] = 1;
          seen_g[g.y[k]] = 1;
          seen_h[h.y[k]] = 1;
        end
        seen_l[l.y] = 1;
        if (b.t[0] || b.t[1] || d.t[0] || d.t[1]) wrong++;
        if (l.x < l.s[l.y] || l.x > 50) wrong++;
      end
    end
    $display("failed %0d, wrong %0d", failed, wrong);
    $display("%4b %4b %4b %4b %4b %4b", seen_a, seen_e, seen_f, seen_g, seen_h, seen_l);
  end
endmodule
