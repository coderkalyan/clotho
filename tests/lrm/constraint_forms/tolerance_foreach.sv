// The loop variable of a foreach gives both the center and the tolerance, for each element
// that a dynamic array has after the same call sizes it (18.4, 18.5.7.1).
module t;
  class C;
    rand int d[];
    constraint size { d.size() inside {[1:3]}; }
    constraint c { foreach (d[i]) d[i] inside {[10 * i +/- (i + 1)]}; }
  endclass

  C c;
  bit seen[3][32];
  bit failed;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1 || !(c.d.size() inside {[1:3]})) failed = 1;
      else
        for (int i = 0; i < c.d.size(); i++)
          if (c.d[i] >= -4 && c.d[i] < 28) seen[i][c.d[i] + 4] = 1;
          else failed = 1;
    end
    $display("failed: %0d", failed);
    for (int i = 0; i < 3; i++) begin
      $write("d[%0d]:", i);
      for (int j = 0; j < 32; j++) if (seen[i][j]) $write(" %0d", j - 4);
      $write("\n");
    end
  end
endmodule
