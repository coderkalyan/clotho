// 28.8, 4.9.6: the control may be a net, a 2-state variable, or an expression, which 4.9.6
// turns into a net.
module top;
  logic v;
  logic k = 1'b1;
  bit cb;
  wire cw;
  assign cw = v;
  wire a, o1, o2, o3;
  assign a = 1'b1;
  tranif1 t1 (a, o1, cw);
  tranif1 t2 (a, o2, cb);
  tranif1 t3 (a, o3, k & v);
  initial begin
    v = 1'b1; cb = 1'b1;
    #1 $display("1 : net=%b bit=%b expression=%b", o1, o2, o3);
    v = 1'b0; cb = 1'b0;
    #1 $display("0 : net=%b bit=%b expression=%b", o1, o2, o3);
  end
endmodule
