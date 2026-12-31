// A select by a random index that `inside` compares with members of different types, one
// comparison in each type (11.4.13, 11.8.1), written again for each iteration of a `foreach`.
module t;
  class Sized;
    rand bit [1:0] y[2];
    bit [7:0] s[4] = '{16, 20, 30, 40};
    constraint c { foreach (y[k]) s[y[k]] inside {8'd16, 20}; }
  endclass

  class Ranges;
    rand bit [1:0] y[2];
    bit [7:0] s[4] = '{16, 20, 30, 40};
    constraint c { foreach (y[k]) s[y[k]] inside {[8'd10:8'd17], [19:21]}; }
  endclass

  class Queue;
    rand bit [1:0] y[2];
    bit [7:0] s[4] = '{16, 20, 30, 40};
    int q[$] = '{16, 20};
    constraint c { foreach (y[k]) s[y[k]] inside {q, 8'd30}; }
  endclass

  class Widths;
    rand bit [2:0] y;
    bit [2:0] s[4] = '{5, 6, 7, 1};
    int w[2] = '{5, 1};
    bit [2:0] v[2] = '{6, 0};
    rand bit t[3];
    constraint c { foreach (t[k]) s[y] inside {w, v}; }
  endclass

  class Bound;
    rand bit [1:0] y;
    rand bit t[2];
    rand bit [7:0] x;
    bit [7:0] s[4] = '{16, 20, 30, 60};
    constraint c { foreach (t[k]) x inside {[s[y]:50]}; }
  endclass

  class With;
    rand bit [1:0] y;
    rand bit t[2];
    bit [7:0] s[4] = '{16, 20, 30, 40};
    constraint c { t.sum() with (int'(s[y] inside {8'd16, 20})) == 2; }
  endclass

  Sized a = new;
  Ranges b = new;
  Queue d = new;
  Widths e = new;
  Bound f = new;
  With g = new;
  bit [1:0] y[2];
  bit [7:0] s[4] = '{16, 20, 30, 40};
  bit [3:0] seen_a, seen_b, seen_d, seen_e, seen_f, seen_g, seen_std;
  int failed, wrong;

  initial begin
    repeat (100) begin
      if (!a.randomize() || !b.randomize() || !d.randomize() || !e.randomize() || !f.randomize() ||
          !g.randomize() || !std::randomize(y) with { foreach (y[k]) s[y[k]] inside {8'd16, 20}; })
        failed++;
      else begin
        foreach (a.y[k]) begin
          seen_a[a.y[k]] = 1;
          seen_b[b.y[k]] = 1;
          seen_d[d.y[k]] = 1;
          seen_std[y[k]] = 1;
        end
        seen_e[e.y] = 1;
        seen_f[f.y] = 1;
        seen_g[g.y] = 1;
        if (f.x < f.s[f.y] || f.x > 50) wrong++;
      end
    end
    $display("failed %0d, wrong %0d", failed, wrong);
    $display("%4b %4b %4b %4b %4b %4b %4b", seen_a, seen_b, seen_d, seen_e, seen_f, seen_g, seen_std);
  end
endmodule
