// 9.7: suspending a SUSPENDED process has no effect, so one resume() is enough.
module t;
  process p;

  initial begin
    p = process::self();
    #5 $display("went on at %0d", $time);
  end

  initial begin
    #1 p.suspend();
    #1 p.suspend();
    #1 p.resume();
  end
endmodule
