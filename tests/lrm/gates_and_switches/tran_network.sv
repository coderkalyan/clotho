// 28.8, 4.9.5: the switches of a connected network are solved together, whatever their order.
module top;
  logic d0, e0, d2, e2;
  wire n0, n1, n2, n3, n4;
  bufif1 g0 (n0, d0, e0);
  bufif1 g2 (n2, d2, e2);
  tran t1 (n4, n3), t2 (n0, n1), t3 (n3, n2), t4 (n2, n1);
  initial begin
    d0 = 1'b0; e0 = 1'b0; d2 = 1'b1; e2 = 1'b1;
    #1 $display("middle: %b %b %b %b %b", n0, n1, n2, n3, n4);
    e2 = 1'b0; e0 = 1'b1;
    #1 $display("end:    %b %b %b %b %b", n0, n1, n2, n3, n4);
  end
endmodule
