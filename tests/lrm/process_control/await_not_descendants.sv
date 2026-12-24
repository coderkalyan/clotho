// 9.7: a process is FINISHED, and await() returns, when the process itself terminates,
// even if a child of it is still active.
module t;
  process p;
  process::state s;

  initial begin
    fork
      begin
        p = process::self();
        fork
          #10 $display("grandchild done at %0d", $time);
        join_none
        #2;
      end
    join_none
    #1 p.await();
    s = p.status();
    $display("await returned at %0d: %s", $time, s.name());
  end
endmodule
