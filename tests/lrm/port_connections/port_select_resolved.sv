// 23.2.2.1, 23.3.3, 6.6.1: a port that is a part-select of a net is one driver of
// those bits. Where the selects of two input ports overlap, the shared bit
// resolves both, and a bit in neither stays z.
module child(a[1:0], a[2:1]);
  input [3:0] a;
endmodule

module top;
  logic [1:0] low = 2'b10, high = 2'b0z;
  child c(low, high);

  initial begin
    #1 $display("first drives the shared bit %b", c.a);
    low = 2'bz0;
    high = 2'b01;
    #1 $display("second drives the shared bit %b", c.a);
    low = 2'b00;
    #1 $display("conflict on the shared bit %b", c.a);
  end
endmodule
