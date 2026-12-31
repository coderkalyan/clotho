// Two dist can each use the variable of the other as an item. The solutions have x equal to y, or x=0
// and y=1. The weights hold for each value of the variable that is an item (18.5.3, 18.3).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint a { x dist {y := 3, 0 := 1}; }
    constraint b { y dist {x := 3, 1 := 1}; }
  endclass

  C c;
  int count[4][4];
  bit failed;

  // By the Hoeffding bound the share of n in total calls is this far from num/den with probability
  // below 5e-9. The result is 0 if total is 0.
  function automatic bit share(int n, int total, int num, int den);
    int d = n * den - total * num;
    return d * d < 10 * total * den * den;
  endfunction

  // For y=1, x is 1 or 0 with 3 to 1. For x=0, y is 0 or 1 with 3 to 1. How often x and y are both 2
  // or both 3 is not checked, because no weight determines it.
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      count[c.x][c.y]++;
    end
    if (failed) $display("a call failed");
    foreach (count[i, j]) if (count[i][j] != 0) $display("x=%0d y=%0d", i, j);
    if (share(count[0][1], count[0][1] + count[1][1], 1, 4)) $display("x for y=1: ok");
    else $display("x for y=1: wrong");
    if (share(count[0][1], count[0][1] + count[0][0], 1, 4)) $display("y for x=0: ok");
    else $display("y for x=0: wrong");
  end
endmodule
