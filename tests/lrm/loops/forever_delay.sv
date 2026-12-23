// 12.7.6, 12.8: forever repeats its statement until something leaves the loop.
module t;
  int n;

  initial begin
    n = 0;
    forever begin
      #5;
      n++;
      $display("%0d at %0d", n, $time);
      if (n == 3) break;
    end
    $display("done at %0d", $time);
  end
endmodule
