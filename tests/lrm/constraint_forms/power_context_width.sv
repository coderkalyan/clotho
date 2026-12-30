// The base takes the width of the other side of the comparison, so the square of a 4-bit
// variable is computed in 8 bits here (11.6.1, 11.8.2).
module t;
  class C;
    rand bit [3:0] b;
    rand bit [7:0] y;
    constraint base { b inside {13, 15}; }
    constraint p { y == b ** 2; }
  endclass

  C c;
  bit seen[16][256];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.b][c.y] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[i, j]) if (seen[i][j]) $display("%0d ** 2: %0d", i, j);
  end
endmodule
