// 15.3.2: a put() lets every waiting process execute for which it returned
// enough keys, and the rest of the keys stay in the bucket.
module top;
  semaphore s = new;
  bit first, second;

  initial begin
    s.get(2);
    first = 1;
  end

  initial begin
    #1 s.get(1);
    second = 1;
  end

  initial begin
    #2 s.put(4);
    #1 $display("returned: %0d %0d", first, second);
    $display("fourth key: %0d", s.try_get() > 0);
    $display("fifth key: %0d", s.try_get() > 0);
  end
endmodule
