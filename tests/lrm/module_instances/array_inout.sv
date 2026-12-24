// 28.3.6, 23.3.3: an inout port of each instance is connected to its own part of the
// vector, in both directions.
module top;
  wire [7:0] bus;
  logic [3:0] en;
  logic [7:0] v = 8'b11_10_01_00;
  logic drive;
  logic [7:0] x = 8'b01_11_00_10;
  assign bus = drive ? x : 8'bzzzzzzzz;
  pad u[3:0](bus, en, v);
  initial begin
    drive = 1'b0;
    en = 4'b0101;
    #1 $display("from the instances: %b", bus);
    en = 4'b0000;
    drive = 1'b1;
    #1 $display("to the instances 3 2 1 0: %b %b %b %b", u[3].io, u[2].io, u[1].io, u[0].io);
  end
endmodule

module pad(inout wire [1:0] io, input logic en, input logic [1:0] v);
  assign io = en ? v : 2'bzz;
endmodule
