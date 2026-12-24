// 23.11: a checker can be bound into a module. v is low at the first clock edge and high
// at the second.
package p;
  checker low(logic clk, logic d);
    assert property (@(posedge clk) !d) else $display("d is high");
  endchecker
endpackage

module tgt(input logic clk);
  logic v = 1'b0;
endmodule

module top;
  logic clk = 1'b0;
  tgt a(clk);
  bind tgt p::low c(clk, v);
  initial begin
    #5 clk = 1'b1;
    #5 $display("first edge done");
    clk = 1'b0;
    a.v = 1'b1;
    #5 clk = 1'b1;
    #5 $display("second edge done");
  end
endmodule
