// 9.7, 9.4.2: a value change while the process is suspended is missed, although the
// value still differs from the one before when the process is resumed.
module t;
  process p;
  int v = 0;

  initial begin
    p = process::self();
    @(v) $display("change to %0d seen at %0d", v, $time);
  end

  initial begin
    #1 p.suspend();
    #1 v = 1;
    #1 p.resume();
    #2 v = 2;
  end
endmodule
