// 9.7: suspend() and resume() have no effect on a FINISHED or KILLED process.
module t;
  process done, killed;

  function void show(string what);
    process::state d, k;
    d = done.status();
    k = killed.status();
    $display("%s: %s %s", what, d.name(), k.name());
  endfunction

  initial begin
    fork
      done = process::self();
      begin
        killed = process::self();
        #10 $display("killed process ran");
      end
    join_none
    #1 killed.kill();
    done.suspend();
    killed.suspend();
    show("after suspend");
    done.resume();
    killed.resume();
    show("after resume");
  end
endmodule
