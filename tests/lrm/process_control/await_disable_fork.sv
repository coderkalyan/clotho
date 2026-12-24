// 9.7, 9.6.3: await() also returns when the process is ended by disable fork. The
// process did not terminate normally, so it is KILLED.
module t;
  process p;
  process::state s;

  initial begin
    fork
      begin
        p = process::self();
        #10 $display("disabled process ran");
      end
    join_none
    #3 disable fork;
  end

  initial begin
    #1 p.await();
    s = p.status();
    $display("await returned at %0d: %s", $time, s.name());
  end
endmodule
