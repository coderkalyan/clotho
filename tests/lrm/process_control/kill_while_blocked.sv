// 9.7: a process killed in a blocking statement goes no further, neither at the kill
// nor when what it waited for arrives, and takes or leaves no key or message.
module t;
  process p[9];
  process target;
  event e;
  bit go = 0;
  semaphore sem;
  mailbox #(int) to_get, to_peek, to_put;
  int got, peeked, taken;

  task inner();
    #3;
  endtask

  task outer();
    inner();
    $display("delay in a task went on");
  endtask

  function void show(string what, process q);
    process::state s;
    s = q.status();
    $display("%s: %s", what, s.name());
  endfunction

  initial begin
    sem = new(0);
    to_get = new;
    to_peek = new;
    to_put = new(1);
    to_put.put(int'(1));
    fork
      begin
        target = process::self();
        #3;
      end
      begin
        p[0] = process::self();
        outer();
      end
      begin
        p[1] = process::self();
        @e $display("event went on");
      end
      begin
        p[2] = process::self();
        wait (go) $display("wait went on");
      end
      begin
        p[3] = process::self();
        wait (target != null);
        target.await();
        $display("await went on");
      end
      begin
        p[4] = process::self();
        fork
          #3;
        join_none
        wait fork;
        $display("wait fork went on");
      end
      begin
        p[5] = process::self();
        sem.get(1);
        $display("semaphore get went on");
      end
      begin
        p[6] = process::self();
        to_get.get(got);
        $display("mailbox get went on");
      end
      begin
        p[7] = process::self();
        to_peek.peek(peeked);
        $display("mailbox peek went on");
      end
      begin
        p[8] = process::self();
        to_put.put(int'(2));
        $display("mailbox put went on");
      end
    join_none
    #1;
    foreach (p[i]) p[i].kill();
    #1 ->e;
    go = 1;
    sem.put(1);
    to_get.put(int'(3));
    to_peek.put(int'(4));
    void'(to_put.try_get(taken));
    #5;
    show("delay in a task", p[0]);
    show("event", p[1]);
    show("wait", p[2]);
    show("await", p[3]);
    show("wait fork", p[4]);
    show("semaphore get", p[5]);
    show("mailbox get", p[6]);
    show("mailbox peek", p[7]);
    show("mailbox put", p[8]);
    $display("key still there: %0d", sem.try_get(1) > 0);
    $display("messages not taken by get: %0d", to_get.num());
    $display("messages left by put: %0d", to_put.num());
  end
endmodule
