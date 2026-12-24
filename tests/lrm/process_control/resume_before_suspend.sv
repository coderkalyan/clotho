// 9.7: resume() on a process that is not suspended does not undo a later suspend().
module t;
  process p;

  initial begin
    p = process::self();
    #10 $display("delay over at %0d", $time);
  end

  initial begin
    #1 p.resume();
    #1 p.suspend();
    #13 p.resume();
  end
endmodule
