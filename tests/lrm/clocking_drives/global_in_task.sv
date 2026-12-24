// 14.14: in a task, $global_clock is that of the module declaring the task, not
// of the module calling it.
module other;
  bit c;
  global clocking @(posedge c); endclocking
  task tick();
    @($global_clock);
  endtask
  initial #7 c = 1;
endmodule

module t;
  bit c;
  global clocking @(posedge c); endclocking
  initial #3 c = 1;
  initial begin
    other.tick();
    $display("%0d", $time);
  end
endmodule
