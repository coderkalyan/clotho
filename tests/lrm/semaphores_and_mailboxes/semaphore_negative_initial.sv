// 15.3.1: the initial value may be negative; keys can be procured only once
// enough have been put to make the number of available keys positive.
module top;
  semaphore s = new(-2);

  initial begin
    $display("at -2: %0d", s.try_get() > 0);
    s.put(2);
    $display("at 0: %0d", s.try_get() > 0);
    s.put(1);
    $display("at 1: %0d", s.try_get() > 0);
    $display("at 0 again: %0d", s.try_get() > 0);
  end
endmodule
