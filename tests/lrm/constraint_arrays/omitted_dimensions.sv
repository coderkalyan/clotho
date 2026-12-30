// One loop iterates over the rows only and one over the columns only. Row 0 has
// one bit set, row 1 has two, and a bit set in row 0 is also set in row 1.
module top;
  class C;
    rand bit a[2][3];
    constraint rows { foreach (a[i]) a[i][0] + a[i][1] + a[i][2] == i + 1; }
    constraint columns { foreach (a[, j]) a[0][j] <= a[1][j]; }
  endclass

  C c;
  bit seen[64];  // indexed by row 0 followed by row 1
  int fails;

  initial begin
    c = new;
    repeat (600) begin
      if (c.randomize() != 1) fails++;
      seen[{c.a[0][0], c.a[0][1], c.a[0][2], c.a[1][0], c.a[1][1], c.a[1][2]}] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[s]) if (seen[s]) $display("%b", 6'(s));
  end
endmodule
