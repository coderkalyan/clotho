// 20.6.2, 20.9: $bits returns an integer and $countones an int, so both are signed in arithmetic.
module top;
  byte arr [2] = '{8'h01, 8'h03};
  initial begin
    $display("$bits - 40 = %0d", $bits(arr) - 40);
    $display("$countones - 5 = %0d", $countones(arr) - 5);
  end
endmodule
