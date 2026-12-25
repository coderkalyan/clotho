// 12.8: break leaves a while-loop whose condition is still true.
module t;
  int n;

  initial begin
    n = 0;
    while (n < 5) begin
      n++;
      if (n == 2) break;
      $display("%0d", n);
    end
    $display("done %0d", n);
  end
endmodule
