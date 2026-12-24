// 9.7: an event triggered while the process is suspended is missed. The next one
// releases it once, and does not end the event control that follows.
module t;
  process p;
  event e;

  initial begin
    p = process::self();
    @e $display("first event seen at %0d", $time);
    @e $display("second event seen at %0d", $time);
  end

  initial begin
    #1 p.suspend();
    #1 ->e;
    #1 p.resume();
    #2 ->e;
    #2 ->e;
  end
endmodule
