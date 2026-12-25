// 23.3.3.5: a net of the size and type of an output port is connected to that port of
// every instance, so each of them drives it.
module top;
  logic [3:0] en, d;
  wire bus;
  drive u[3:0](en, d, bus);
  initial begin
    en = 4'b0100; d = 4'b0100;
    #1 $display("u[2] drives 1: %b", bus);
    en = 4'b0001; d = 4'b1110;
    #1 $display("u[0] drives 0: %b", bus);
    en = 4'b1000; d = 4'b1000;
    #1 $display("u[3] drives 1: %b", bus);
  end
endmodule

module drive(input logic en, input logic d, output wire q);
  assign q = en ? d : 1'bz;
endmodule
