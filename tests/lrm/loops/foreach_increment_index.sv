// 12.7.3: a foreach loop variable is read-only, so it cannot be incremented.
module t;
  int a [2];

  initial
    foreach (a[i]) begin
      i++;
      $display("%0d", i);
    end
endmodule
