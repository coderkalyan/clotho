// A constraint under a false random guard does not restrict its variables, even where it
// contains 0 to a negative power, whose result is x (18.5.5, Table 11-4).
module t;
  class C;
    rand bit signed [2:0] b, e, y;
    constraint operands { b inside {0, 2}; e inside {-1, 1}; }
    constraint p { b != 0 -> y == b ** e; }
  endclass

  C c;
  bit seen[3][3][8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.b][c.e + 1][c.y + 4] = 1;
    end
    $display("failed: %0d", failed);
    for (int b = 0; b <= 2; b += 2)
      for (int e = -1; e <= 1; e += 2) begin
        $write("b=%0d e=%0d y:", b, e);
        for (int i = 0; i < 8; i++) if (seen[b][e + 1][i]) $write(" %0d", i - 4);
        $write("\n");
      end
  end
endmodule
