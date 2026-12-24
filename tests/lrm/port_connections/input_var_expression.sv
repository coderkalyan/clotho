// 23.3.3, 23.3.3.2: the expression on an input variable port is a continuous
// assignment, so the port follows every operand.
module child(input var logic [7:0] p);
endmodule

module top;
  logic [7:0] a = 8'd10, b = 8'd5;
  child c(a - b);

  initial begin
    #1 $display("start %0d", c.p);
    a = 8'd20;
    #1 $display("a changed %0d", c.p);
    b = 8'd1;
    #1 $display("b changed %0d", c.p);
  end
endmodule
