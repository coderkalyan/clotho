// 15.3.1 to 15.3.4, G.3: the argument of each method is named keyCount.
module top;
  semaphore s = new(.keyCount(3));

  initial begin
    s.put(.keyCount(2));
    s.get(.keyCount(3));
    $display("three of two: %0d", s.try_get(.keyCount(3)) > 0);
    $display("two of two: %0d", s.try_get(.keyCount(2)) > 0);
  end
endmodule
