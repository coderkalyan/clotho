// 12.7.3, 9.3.5: the label names the loop's implicit block. There is one block
// for the statement, not one per dimension.
module t;
  int a [1][1];

  initial
    scan: foreach (a[i, j]) begin : body
      $display("%m");
    end
endmodule
