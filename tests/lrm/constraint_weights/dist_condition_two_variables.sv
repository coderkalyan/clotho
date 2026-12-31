// The branches of a random condition can have a dist on different variables. Each dist only applies in
// its own branch, and the other variable is uniform there (18.5.3, 18.5.6, 18.5.9).
module t;
  class C;
    rand bit g, x, y;
    constraint c {
      if (g) x dist {0 := 1, 1 := 3};
      else y dist {0 := 3, 1 := 1};
    }
  endclass

  C c;
  int count[2][2][2];
  int total[2];
  bit failed;

  // By the Hoeffding bound the share of n in total calls is this far from num/den with probability
  // below 5e-9. The result is 0 if total is 0.
  function automatic bit share(int n, int total, int num, int den);
    int d = n * den - total * num;
    return d * d < 10 * total * den * den;
  endfunction

  // How often g is 1 is not checked: the weights only give the shares of x and y for each g.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      count[c.g][c.x][c.y]++;
      total[c.g]++;
    end
    if (failed) $display("a call failed");
    if (share(count[1][0][0], total[1], 1, 8) && share(count[1][0][1], total[1], 1, 8)
        && share(count[1][1][0], total[1], 3, 8) && share(count[1][1][1], total[1], 3, 8))
      $display("if: ok");
    else $display("if: wrong");
    if (share(count[0][0][0], total[0], 3, 8) && share(count[0][1][0], total[0], 3, 8)
        && share(count[0][0][1], total[0], 1, 8) && share(count[0][1][1], total[0], 1, 8))
      $display("else: ok");
    else $display("else: wrong");
  end
endmodule
