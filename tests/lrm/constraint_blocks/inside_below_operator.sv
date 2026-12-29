// inside is an operand of another operator (11.4.13). The 32 solutions are the pairs where
// both sides agree: 8 where both hold, 24 where neither does.
module t;
  class C;
    rand bit [2:0] x, y;
    constraint c { (x inside {1, [3:5]}) == (y inside {[6:$]}); }
  endclass

  C c;
  bit seen[8][8];
  bit failed;
  int n;

  initial begin
    c = new;
    repeat (3000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x][c.y] = 1;
    end
    $display("failed: %0d", failed);
    n = 0;
    foreach (seen[i, j]) if (seen[i][j]) n++;
    $display("pairs: %0d", n);
  end
endmodule
