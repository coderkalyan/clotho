// 9.7, 9.3.2, 9.6.1, 15.3.3: what the process waits for happens at 5, while it is
// suspended, and still holds when it is resumed at 10, so it goes on then.
module t;
  process p[4];
  process target;
  semaphore sem;
  int went_on[4];

  initial begin
    sem = new(0);
    fork
      begin
        p[0] = process::self();
        fork
          #5;
        join
        went_on[0] = $time;
      end
      begin
        p[1] = process::self();
        fork
          #5;
        join_none
        wait fork;
        went_on[1] = $time;
      end
      begin
        p[2] = process::self();
        wait (target != null);
        target.await();
        went_on[2] = $time;
      end
      begin
        p[3] = process::self();
        sem.get(1);
        went_on[3] = $time;
      end
      begin
        target = process::self();
        #5;
      end
    join_none
    #1;
    foreach (p[i]) p[i].suspend();
    #4 sem.put(1);
    #5;
    foreach (p[i]) p[i].resume();
    #5;
    $display("join: went on at %0d", went_on[0]);
    $display("wait fork: went on at %0d", went_on[1]);
    $display("await: went on at %0d", went_on[2]);
    $display("semaphore get: went on at %0d", went_on[3]);
  end
endmodule
