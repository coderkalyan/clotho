// 15.3.2, 15.3.3, 15.3.4: put(), get() and try_get() move one key by default.
module top;
  semaphore s = new(3);

  initial begin
    s.get();
    $display("after get, three keys: %0d", s.try_get(3) > 0);
    $display("after get, two keys: %0d", s.try_get(2) > 0);
    s.put();
    $display("after put, two keys: %0d", s.try_get(2) > 0);
    s.put();
    $display("after two puts, try_get: %0d", s.try_get() > 0);
    $display("one key left: %0d", s.try_get(1) > 0);
    $display("another: %0d", s.try_get(1) > 0);
  end
endmodule
