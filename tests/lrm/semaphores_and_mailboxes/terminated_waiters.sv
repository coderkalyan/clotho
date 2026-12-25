// 15.3.2, 15.3.3, 15.4.3, 15.4.5 with 9.7: a process has terminated when kill()
// returns, so it no longer waits. In each case a killed process was first in
// the queue and a live one stands behind it.
module top;
  semaphore s = new;
  mailbox #(int) m = new;
  mailbox #(int) full = new(1);
  process dead [3];
  bit returned;
  int lost, got, first, second;

  initial
    fork
      begin
        dead[0] = process::self();
        #1 s.get();
      end
      begin
        dead[1] = process::self();
        #1 m.get(lost);
      end
      begin
        dead[2] = process::self();
        #1 full.put(int'(2));
      end
      begin
        #2 s.get();
        returned = 1;
      end
      #2 m.get(got);
      #2 full.put(int'(3));
    join

  initial begin
    full.put(int'(1));
    #3;
    foreach (dead[i]) dead[i].kill();
    s.put();
    m.put(int'(7));
    full.get(first);
    #1 $display("semaphore get returned: %0d", returned);
    $display("mailbox get: %0d", got);
    void'(full.try_get(second));
    $display("mailbox put: %0d then %0d", first, second);
    $display("num: %0d", full.num());
  end
endmodule
