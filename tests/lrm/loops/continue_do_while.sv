// 12.8: continue in a do...while-loop goes to the test at the end, which may
// repeat the loop or end it, and not back to the start of the body.
module t;
  int n;

  initial begin
    n = 0;
    do begin
      n++;
      if (n == 2 || n == 4) continue;
      $display("%0d", n);
    end while (n < 4);
    $display("done %0d", n);
  end
endmodule
