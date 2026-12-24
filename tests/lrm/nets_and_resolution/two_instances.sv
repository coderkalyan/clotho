// 6.5: the same assignment in two instances of a module is two drivers of the net they share.
module drv(input wire en, input wire [3:0] d, output wire [3:0] o);
  assign o = en ? d : 4'bzzzz;
endmodule

module top;
  logic e1, e2;
  wire [3:0] bus;
  drv u1 (e1, 4'b0011, bus);
  drv u2 (e2, 4'b1100, bus);
  initial begin
    e1 = 1'b0;
    e2 = 1'b0;
    #1 $display("none %b", bus);
    e1 = 1'b1;
    #1 $display("first %b", bus);
    e2 = 1'b1;
    #1 $display("both %b", bus);
    e1 = 1'b0;
    #1 $display("second %b", bus);
  end
endmodule
