// A query of what a random index selects is asked of that element: of an associative array
// its number of elements (20.7), also through a slice of the selected queue.
module t;
  class C;
    int am[2][int];
    int q[2][$];
    rand bit y;
    rand bit w;
    rand int x;
    constraint c { $size(am[y]) == 2; x == $size(q[w][0:1]); }
  endclass

  C c = new;
  int good;

  initial begin
    c.am[0][5] = 1;
    c.am[1][5] = 1;
    c.am[1][9] = 1;
    c.q[0] = '{1, 2, 3};
    c.q[1] = '{1, 2, 3};
    repeat (100) if (c.randomize() && c.y == 1 && c.x == 2) good++;
    $display("%0d", good);
  end
endmodule
