// 6.5: an assignment in a task is a procedural assignment like any other.
module top;
  logic a;
  logic v; assign v = a; task set(); v = 1'b0; endtask initial set();
endmodule
