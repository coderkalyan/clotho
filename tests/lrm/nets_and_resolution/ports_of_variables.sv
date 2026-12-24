// 6.5: variables may be connected to input and output ports, a net to an inout port.
module child(input var logic i, output var logic o, inout wire p);
  always_comb o = ~i;
  assign p = i ? 1'b0 : 1'bz;
endmodule

module top;
  logic a, q;
  wire w;
  assign (weak1, weak0) w = 1'b1;
  child u (a, q, w);
  initial begin
    a = 1'b1;
    #1 $display("%b %b", q, w);
    a = 1'b0;
    #1 $display("%b %b", q, w);
  end
endmodule
