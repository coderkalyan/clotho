// 9.7, 9.6.1, 9.6.3: kill() and disable fork end suspended children too. They have then
// terminated for wait fork, and resume() does not revive them.
module t;
  process p[4];

  function void show(string what, process q);
    process::state s;
    s = q.status();
    $display("  %s: %s", what, s.name());
  endfunction

  task spawn();
    fork
      begin
        p[0] = process::self();
        #20 $display("  waiting process ran");
      end
      begin
        p[1] = process::self();
        #20 $display("  process suspended in its delay ran");
      end
      begin
        p[2] = process::self();
        #3 $display("  process suspended past its delay ran");
      end
      begin
        p[3] = process::self();
        p[3].suspend();
        $display("  process suspended by itself ran");
      end
    join_none
    #1;
    p[1].suspend();
    p[2].suspend();
    #4;
  endtask

  task report(string how);
    $display("%s: wait fork returned at %0d", how, $time);
    foreach (p[i]) p[i].resume();
    show("waiting", p[0]);
    show("suspended in its delay", p[1]);
    show("suspended past its delay", p[2]);
    show("suspended by itself", p[3]);
    #35;
  endtask

  initial begin
    spawn();
    foreach (p[i]) p[i].kill();
    wait fork;
    report("kill");
    spawn();
    disable fork;
    wait fork;
    report("disable fork");
  end
endmodule
