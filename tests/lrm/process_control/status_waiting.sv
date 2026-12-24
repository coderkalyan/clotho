// 9.7: a process blocked in any blocking statement is WAITING.
module t;
  process p[7];
  event e;
  bit go;
  semaphore sem;

  function void show(string what, process q);
    process::state s;
    s = q.status();
    $display("%s: %s", what, s.name());
  endfunction

  initial begin
    sem = new(0);
    fork
      begin
        p[0] = process::self();
        #100;
      end
      begin
        p[1] = process::self();
        @e;
      end
      begin
        p[2] = process::self();
        wait (go);
      end
      begin
        p[3] = process::self();
        fork
          #100;
        join
      end
      begin
        p[4] = process::self();
        fork
          #100;
        join_none
        wait fork;
      end
      begin
        p[5] = process::self();
        wait (p[0] != null);
        p[0].await();
      end
      begin
        p[6] = process::self();
        sem.get(1);
      end
    join_none
    #1;
    show("delay", p[0]);
    show("event", p[1]);
    show("wait", p[2]);
    show("join", p[3]);
    show("wait fork", p[4]);
    show("await", p[5]);
    show("semaphore get", p[6]);
  end
endmodule
