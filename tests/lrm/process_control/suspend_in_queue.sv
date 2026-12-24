// 9.7, 15.3.3, 15.4.5. This is a ruling, the clauses leave it open: a suspended process
// is passed over in the queue of a semaphore or mailbox but keeps its place. A arrived
// first and is suspended for the first key or message only.
module t;
  semaphore sem = new(0);
  mailbox #(int) mbx = new;
  process sem_a, mbx_a;
  int a, b, c;

  initial begin
    sem_a = process::self();
    sem.get(1);
    $display("semaphore: A served at %0d", $time);
  end

  initial begin
    #1 sem.get(1);
    $display("semaphore: B served at %0d", $time);
  end

  initial begin
    #2 sem.get(1);
    $display("semaphore: C served at %0d", $time);
  end

  initial begin
    #3 sem_a.suspend();
    sem.put(1);
    #1 sem_a.resume();
    sem.put(1);
    #1 sem.put(1);
  end

  initial begin
    #10 mbx_a = process::self();
    mbx.get(a);
    $display("mailbox: A got message %0d at %0d", a, $time);
  end

  initial begin
    #11 mbx.get(b);
    $display("mailbox: B got message %0d at %0d", b, $time);
  end

  initial begin
    #12 mbx.get(c);
    $display("mailbox: C got message %0d at %0d", c, $time);
  end

  initial begin
    #13 mbx_a.suspend();
    mbx.put(int'(1));
    #1 mbx_a.resume();
    mbx.put(int'(2));
    #1 mbx.put(int'(3));
  end
endmodule
