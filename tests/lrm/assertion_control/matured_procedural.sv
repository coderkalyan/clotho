// 20.11, 16.14.6: a matured procedural instance that waits for its clock still starts after Off. Kill
// discards it, so an On before the clock does not bring it back.
module top;
  bit arm, clk, ran;
  bit v = 1;

  always @(posedge arm) begin
    a1: assert property (@(posedge clk) v) ran = 1;
  end

  task queue_one;
    ran = 0;
    #5 arm = 1;
    #5 arm = 0;
  endtask

  task tick(string what);
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: ran %0d", what, ran);
  endtask

  initial begin
    queue_one;
    $assertoff;
    tick("Off");
    $asserton;
    queue_one;
    $assertkill;
    $asserton;
    tick("Kill");
  end
endmodule
