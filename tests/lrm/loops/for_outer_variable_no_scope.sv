// 12.7.1: a for-loop that declares no variable creates no implicit block.
module t;
  int i;

  initial
    for (i = 0; i < 1; i++) begin : body
      $display("%m");
    end
endmodule
