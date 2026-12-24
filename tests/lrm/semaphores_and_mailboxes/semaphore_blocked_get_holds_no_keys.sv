// 15.3.3, 15.3.4: a get() that is still blocked has not reduced the number of
// available keys, so try_get() can procure them.
module top;
  semaphore s = new(2);
  bit returned;

  initial begin
    s.get(3);
    returned = 1;
  end

  initial begin
    #1 $display("try_get(2): %0d", s.try_get(2) > 0);
    s.put(3);
    #1 $display("get(3) returned: %0d", returned);
  end
endmodule
