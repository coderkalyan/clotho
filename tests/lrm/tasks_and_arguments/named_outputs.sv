module top;
  int high;
  int low;
  task divide(input int n, output int high, output int low);
    high = n / 10;
    low = n % 10;
  endtask
  initial begin
    divide(.low(high), .n(42), .high(low));
    $display("high=%0d low=%0d", high, low);
  end
endmodule
