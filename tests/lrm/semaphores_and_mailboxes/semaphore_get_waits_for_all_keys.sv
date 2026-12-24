// 15.3.2, 15.3.3: get() blocks until the whole number of keys is available,
// returns in the time step of the put() that completes it, and removes them.
module top;
  semaphore s = new(1);
  int returned_at = -1;

  initial begin
    s.get(3);
    returned_at = $time;
  end

  initial begin
    #5 s.put();
    #5 $display("two of three keys: %0d", returned_at);
    s.put();
    #5 $display("three of three keys: %0d", returned_at);
    $display("key left: %0d", s.try_get() > 0);
  end
endmodule
