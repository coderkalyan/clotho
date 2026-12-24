// 6.6.4, 6.7.1: each bit of a trireg vector is driven or holds its charge on its own.
module top;
  logic [3:0] d;
  trireg [3:0] t;
  assign t = d;
  initial begin
    d = 4'b1010;
    #1 $display("%b", t);
    d = 4'bz1z0;
    #1 $display("%b", t);
    d = 4'b0zzz;
    #1 $display("%b", t);
  end
endmodule
