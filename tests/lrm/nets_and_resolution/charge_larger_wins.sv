// 6.6.4.1, Figure 6-2: when two charged triregs are connected, the smaller takes the value
// of the larger.
module top;
  logic a, b, c;
  trireg (large) la;
  trireg (small) sm;
  nmos n1 (la, c, a);
  tranif1 t1 (la, sm, b);
  initial begin
    a = 1'b1;
    b = 1'b1;
    c = 1'b1;
    #5 $display("%b %b", la, sm);
    #5 b = 1'b0;
    #5 $display("%b %b", la, sm);
    #5 c = 1'b0;
    #5 $display("%b %b", la, sm);
    #5 a = 1'b0;
    #5 $display("%b %b", la, sm);
    #5 b = 1'b1;
    #5 $display("%b %b", la, sm);
  end
endmodule
