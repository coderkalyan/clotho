// 6.6.4.1, Figure 6-3: a small trireg shows the large charge while it is connected to a
// large trireg, and its own small charge once disconnected.
module top;
  wire a = 1'b1;
  logic b, c;
  trireg (large) la;
  trireg (small) sm;
  tranif1 t1 (a, la, b);
  tranif1 t2 (la, sm, c);
  initial begin
    b = 1'b1;
    c = 1'b1;
    #5 $display("%v %v", la, sm);
    #5 b = 1'b0;
    #5 $display("%v %v", la, sm);
    #5 c = 1'b0;
    #5 $display("%v %v", la, sm);
    #5 c = 1'b1;
    #5 $display("%v %v", la, sm);
    #5 c = 1'b0;
    #5 $display("%v %v", la, sm);
  end
endmodule
