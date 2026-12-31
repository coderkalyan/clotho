// A reduction in a foreach reads the elements that the values of its loop variables select, and
// one in a with clause those that the enclosing iterator selects (18.5.7.2).
module t;
  class C;
    rand int x[-1:0][3], y[2][3], z[2][3], w[2], v[2], u[2];
    int m[-1:0][2];
    int n[2][2];
    int deep[2][3][2];
    int two[2] = '{1, 2};
    constraint row { foreach (x[i,j]) x[i][j] == m[i].sum() + j; }
    constraint cell_ { foreach (y[i,j]) y[i][j] == deep[i][j].sum(); }
    constraint clause { foreach (z[i,j]) z[i][j] == n[i].sum() with (item * (j + 1)); }
    constraint inner { foreach (w[k]) foreach (n[i]) w[k] > n[i].sum(); }
    constraint bound { foreach (w[k]) w[k] < n[1].sum() + 2; }
    constraint nested { foreach (v[i]) v[i] == two.sum() with (item * n[i].sum()); }
    constraint of_item { foreach (u[i]) u[i] == two.sum() with (n[item - 1].sum() + i); }
  endclass

  C c = new;

  task check_with(int base);
    foreach (c.m[i,k]) c.m[i][k] = base * (i + 2) + k;
    foreach (c.n[i,k]) c.n[i][k] = base * (i + 1) + k;
    foreach (c.deep[i,j,k]) c.deep[i][j][k] = base * (100 * i + 10 * j) + k;
    $display("returned %0d", c.randomize());
    foreach (c.x[i]) $display("x[%0d] %0d %0d %0d", i, c.x[i][0], c.x[i][1], c.x[i][2]);
    foreach (c.y[i]) $display("y[%0d] %0d %0d %0d", i, c.y[i][0], c.y[i][1], c.y[i][2]);
    foreach (c.z[i]) $display("z[%0d] %0d %0d %0d", i, c.z[i][0], c.z[i][1], c.z[i][2]);
    $display("w %0d %0d", c.w[0], c.w[1]);
    $display("v %0d %0d", c.v[0], c.v[1]);
    $display("u %0d %0d", c.u[0], c.u[1]);
  endtask

  initial begin
    check_with(1);
    check_with(5);
  end
endmodule
