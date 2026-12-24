// 28.4: the number of inputs does not alter the propagation delay.
module top;
  logic a = 1'b0;
  wire o2, o5;
  and #4 g1 (o2, a, 1'b1);
  and #4 g2 (o5, a, 1'b1, 1'b1, 1'b1, 1'b1);
  initial begin
    #10 a = 1'b1;
    #3 $display("+3: %b %b", o2, o5);
    #2 $display("+5: %b %b", o2, o5);
  end
endmodule
