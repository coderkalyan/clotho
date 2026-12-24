// 12.8: continue ends the iteration for the current set of loop variable
// values, not the rest of the current row.
module t;
  int a [2][3];

  initial
    foreach (a[i, j]) begin
      if (j == 1) continue;
      $display("%0d %0d", i, j);
    end
endmodule
