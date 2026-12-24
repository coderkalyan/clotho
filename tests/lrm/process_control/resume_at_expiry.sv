// 9.7: a process resumed in the time step in which its delay expires goes on in that
// step, once, whichever comes first. The next delay is whole.
module t;
  process p;

  initial begin
    p = process::self();
    #10 $display("first delay over at %0d", $time);
    #10 $display("second delay over at %0d", $time);
  end

  initial begin
    #3 p.suspend();
    #7 p.resume();
  end
endmodule
