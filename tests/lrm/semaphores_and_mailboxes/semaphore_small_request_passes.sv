// 15.3.2, 15.3.3, a ruling: a get() is served whenever enough keys are available
// for it, even if an earlier and larger request still waits. This holds for a
// process in the queue and for one that has just arrived. Among the waiting
// processes that can be served, the earliest goes first.
module top;
  semaphore s = new;
  semaphore t = new(1);
  bit three_keys, one_key_1, one_key_2;
  bit newcomer;

  initial begin
    #1 s.get(3);
    three_keys = 1;
  end

  initial begin
    #2 s.get(1);
    one_key_1 = 1;
  end

  initial begin
    #3 s.get(1);
    one_key_2 = 1;
  end

  initial #1 t.get(2);

  initial begin
    #2 t.get(1);
    newcomer = 1;
  end

  initial begin
    #5 s.put(1);
    #1 $display("queued, one key: %0d %0d %0d", three_keys, one_key_1, one_key_2);
    s.put(3);
    #1 $display("queued, three more: %0d %0d %0d", three_keys, one_key_1, one_key_2);
    $display("newcomer: %0d", newcomer);
  end
endmodule
