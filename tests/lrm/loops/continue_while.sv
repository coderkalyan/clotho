// 12.8: continue in a while-loop goes on to the test, which may end the loop.
module t;
  int n;

  initial begin
    n = 0;
    while (n < 4) begin
      n++;
      if (n == 2 || n == 4) continue;
      $display("%0d", n);
    end
    $display("done %0d", n);
  end
endmodule
