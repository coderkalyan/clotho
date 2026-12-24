// 12.8, 12.7.2: an iteration cut short by continue still counts.
module t;
  int n;

  initial begin
    n = 0;
    repeat (3) begin
      n++;
      if (n == 2) continue;
      $display("%0d", n);
    end
    $display("done %0d", n);
  end
endmodule
