// 9.7: a process whose wait condition is true when it is resumed goes on at once.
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
    #1 p.resume();
  end
endmodule
