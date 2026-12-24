// 12.8: continue in a forever-loop, which has no control, starts the next
// iteration.
module t;
  int n;

  initial begin
    n = 0;
    forever begin
      n++;
      if (n == 2) continue;
      if (n == 4) break;
      $display("%0d", n);
    end
    $display("done %0d", n);
  end
endmodule
