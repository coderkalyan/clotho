// inside is an operand of a constraint's own operators: an implication and an if with an inside set,
// as in the MyBus example of 18.3. The pairs are the solutions (LRM 11.4.13, 18.5.5, 18.5.6).
module t;
  class C;
    rand bit m;
    rand bit [2:0] x;
    constraint c { m -> x inside {[1:2]}; if (x inside {0, [6:7]}) !m; else m; }
  endclass

  C c;
  bit seen[2][8];
  bit failed;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.m][c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("mx:");
    foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
