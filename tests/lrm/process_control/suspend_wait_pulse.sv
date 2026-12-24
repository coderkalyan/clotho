// 9.7: a wait condition that was true only while the process was suspended does not count.
module t;
  process p;
  bit go = 0;

  initial begin
    p = process::self();
    wait (go);
    $display("went on at %0d", $time);
  end

  initial begin
    #1 p.suspend();
    #1 go = 1;
    #1 go = 0;
    #1 p.resume();
    #2 go = 1;
  end
endmodule
