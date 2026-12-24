// 15.3.3: a put() that returns too few keys does not cost the first waiting
// process its place in the queue.
module top;
  semaphore s = new;
  bit first, second;

  initial begin
    #1 s.get(2);
    first = 1;
  end

  initial begin
    #2 s.get(2);
    second = 1;
  end

  initial begin
    #3 s.put(1);
    #1 $display("one key: %0d %0d", first, second);
    s.put(1);
    #1 $display("two keys: %0d %0d", first, second);
  end
endmodule
