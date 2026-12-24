// 13.4 b), 9.7: await() is a task, so a function shall not call it.
module t;
  process p;

  function void freeze(process q);
    q.suspend();
  endfunction

  function void thaw(process q);
    q.resume();
  endfunction

  function void stop(process q);
    q.await();
  endfunction

  initial begin
    fork
      begin
        p = process::self();
        #5 $display("process ran at %0d", $time);
        #5 $display("process ran at %0d", $time);
      end
    join_none
    #1 freeze(p);
    #6 thaw(p);
    #1 stop(p);
    #20 $display("done");
  end
endmodule
