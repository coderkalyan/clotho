// 12.7.1: each part may be omitted; without a condition the loop goes on.
module t;
  int n;

  initial begin
    n = 0;
    for (; n < 2; )
      n++;
    $display("condition only %0d", n);
    for (;;) begin
      if (n == 5) break;
      n++;
    end
    $display("no parts %0d", n);
  end
endmodule
