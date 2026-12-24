// A delay control is illegal even if it is zero and inside another statement.
module top;
  int n = 0;

  initial #1 $finish;

  final begin
    if (n == 0) #0;
    $display("n=%0d", n);
  end
endmodule
