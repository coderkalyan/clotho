// A power that is an operand of a larger expression takes the width of that expression, so the
// square of a 4-bit variable is computed in 8 bits before 1 is added (11.6.1, 11.8.2).
module t;
  class C;
    rand bit [3:0] b;
    rand bit [7:0] y;
    constraint base { b inside {9, 15}; }
    constraint p { y == b ** 2 + 8'd1; }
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
    foreach (seen[i, j]) if (seen[i][j]) $display("%0d ** 2 + 1: %0d", i, j);
  end
endmodule
