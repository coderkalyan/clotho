// 10.6, 4.9.2: a force statement that has been released can be executed again. It then
// uses the current value of its own source and ignores the source of any other force.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] b = 4'd8;
  logic [3:0] v = 4'd1;

  task force_from(input logic use_b);
    if (use_b)
      force v = b;
    else
      force v = a;
  endtask

  initial begin
    force_from(1'b0);
    #1 $display("from a: %0d", v);
    release v;
    a = 4'd6;
    #1 $display("released, a changed: %0d", v);
    force_from(1'b1);
    #1 $display("from b: %0d", v);
    release v;
    force_from(1'b0);
    #1 $display("from a again: %0d", v);
    b = 4'd9;
    #1 $display("b changed: %0d", v);
    a = 4'd7;
    #1 $display("a changed: %0d", v);
  end
endmodule
