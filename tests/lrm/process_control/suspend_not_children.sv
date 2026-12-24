// 9.7: suspend() stops the given process only; its child keeps running.
module t;
  process p;

  initial begin
    p = process::self();
    fork
      #5 $display("child done at %0d", $time);
    join_none
    #3 $display("parent went on at %0d", $time);
  end

  initial begin
    #1 p.suspend();
    #9 p.resume();
  end
endmodule
