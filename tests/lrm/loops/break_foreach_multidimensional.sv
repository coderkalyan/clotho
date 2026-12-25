// 12.8: break leaves the entire foreach-loop, not only the current dimension.
module t;
  int a [3][3];

  initial begin
    foreach (a[i, j]) begin
      if (i == 1 && j == 1) break;
      $display("%0d %0d", i, j);
    end
    $display("done");
  end
endmodule
