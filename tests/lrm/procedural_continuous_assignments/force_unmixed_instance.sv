// 10.6.2: each instance has its own variable. Only the one that is forced has to be
// assigned in one way.
module child;
  logic [1:0] v;
endmodule

module top;
  logic a = 1'b0;
  child u1();
  child u2();
  assign u1.v[0] = a;
  initial begin
    u1.v[1] = 1'b1;
    u2.v = 2'b10;
    force u2.v = 2'b01;
    u2.v = 2'b11;
    #1 $display("forced %b %b", u1.v, u2.v);
    release u2.v;
    #1 $display("released %b", u2.v);
  end
endmodule
