// 9.4.2: while a process waits at a control in its body, events of its leading
// control neither satisfy that wait nor are remembered for later.
module top;
  logic clk = 0, other = 0, en = 1, done = 0, c = 0;
  int n = 0;
  string edge_log, list_log, iff_log, task_log, fork_log, repeat_log, same_log;

  task wait_done();
    @(posedge done);
  endtask

  always @(posedge clk) begin
    @(posedge done);
    edge_log = {edge_log, $sformatf(" %0d", $time)};
  end

  always @(clk or other) begin
    @(posedge done);
    list_log = {list_log, $sformatf(" %0d", $time)};
  end

  always @(posedge clk iff en) begin
    @(posedge done);
    iff_log = {iff_log, $sformatf(" %0d", $time)};
  end

  always @(posedge clk) begin
    wait_done();
    task_log = {task_log, $sformatf(" %0d", $time)};
  end

  always @(posedge clk) begin
    fork
      @(posedge done);
    join
    fork_log = {fork_log, $sformatf(" %0d", $time)};
  end

  always @(posedge clk) begin
    repeat (2) @(posedge done);
    repeat_log = {repeat_log, $sformatf(" %0d", $time)};
  end

  always @(posedge clk) n++;

  // c rises at 1, 3 and 5 and falls at 2, 4 and 6.
  always @(c) begin
    @(posedge c);
    same_log = {same_log, $sformatf(" %0d", $time)};
  end

  initial repeat (6) #1 c = !c;

  // The process with the leading list waits for done from t=1 on.
  initial begin
    #10 other = 1;
    #10 other = 0;
  end

  initial begin
    repeat (40) begin
      #1 clk = 1;
      #1 clk = 0;
    end
    #1 done = 1;  // t=81
    #1 done = 0;
    #1 done = 1;  // t=83
    #1 $display("leading posedge:%s", edge_log);
    $display("leading list:%s", list_log);
    $display("leading iff:%s", iff_log);
    $display("wait in a task:%s", task_log);
    $display("wait in a forked child:%s", fork_log);
    $display("wait in a repeat:%s", repeat_log);
    $display("wait on the same signal:%s", same_log);
    $display("edges seen by a free process: %0d", n);
  end
endmodule
