// 13.3.2: an automatic task may execute an assign and a force as long as neither
// refers to the task's automatic variables. Both outlive the call.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] q;
  logic [3:0] v = 4'd0;

  task automatic t(input logic enable);
    if (enable) begin
      assign q = a;
      force v = a;
    end
  endtask

  initial begin
    t(1'b1);
    #1 $display("start: %0d %0d", q, v);
    a = 4'd6;
    #1 $display("a changed: %0d %0d", q, v);
  end
endmodule
