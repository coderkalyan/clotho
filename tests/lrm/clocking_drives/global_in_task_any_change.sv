// 14.14: the same as global_in_task for a global clocking without an edge: the
// task waits for each change of the signal, up or down.
module other;
  bit c;
  global clocking @(c); endclocking
  task tick();
    @($global_clock);
  endtask
  initial begin
    #7 c = 1;
    #5 c = 0;
  end
endmodule

module t;
  bit c;
  global clocking @(c); endclocking
  initial begin
    #3 c = 1;
    #6 c = 0;
  end
  initial begin
    other.tick();
    $display("up: %0d", $time);
    other.tick();
    $display("down: %0d", $time);
  end
endmodule
