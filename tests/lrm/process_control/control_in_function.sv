// 13.4 c), 9.7: a function may suspend, resume and kill another process.
module t;
  process p;

  function void freeze(process q);
    q.suspend();
  endfunction

  function void thaw(process q);
    q.resume();
  endfunction

  function void stop(process q);
    q.kill();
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
