// A dynamic array that is state is read at the size it has in each call: by a reduction, by
// inside, by unique and by a random index (7.12.3, 11.4.13, 18.5.4, 18.5.7.1).
module t;
  class C;
    rand bit [3:0] n, x, y;
    rand bit [2:0] i;
    bit [3:0] s[];
    constraint sum { n == s.sum(); }
    constraint member { x inside {s}; }
    constraint distinct { unique {y, s}; y < 4; }
    constraint index { s[i] != 1; }
  endclass

  C c;

  task automatic check();
    bit failed, wrong;
    bit seen_x[16], seen_y[16];
    bit seen_i[8];
    int n;
    repeat (600) begin
      if (c.randomize() != 1) failed = 1;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
      seen_i[c.i] = 1;
      n = c.n;
    end
    $write("failed: %0d, n: %0d, x:", failed, n);
    foreach (seen_x[k]) if (seen_x[k]) $write(" %0d", k);
    $write(", y:");
    foreach (seen_y[k]) if (seen_y[k]) $write(" %0d", k);
    $write(", i:");
    foreach (seen_i[k]) if (seen_i[k]) $write(" %0d", k);
    $write("\n");
  endtask

  initial begin
    c = new;
    c.s = '{1, 2};
    check();
    c.s = new[3] (c.s);
    c.s[2] = 3;
    check();
  end
endmodule
