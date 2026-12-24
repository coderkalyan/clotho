// Each block of a generate loop has its own final procedure, which uses that
// block's index. Whichever is last prints the sum.
module top;
  int done = 0;
  int sum = 0;

  initial #5 $finish;

  for (genvar i = 1; i <= 2; i++) begin : g
    final begin
      sum += i;
      done++;
      if (done == 2) $display("sum=%0d", sum);
    end
  end
endmodule
