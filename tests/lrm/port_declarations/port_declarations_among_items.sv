// In a non-ANSI module, port declarations may stand anywhere among the items.
module m(a, y);
  localparam int W = 4;
  wire [W-1:0] mask;
  assign mask = 4'b0110;
  input [W-1:0] a;
  wire [W-1:0] mixed;
  assign mixed = a ^ mask;
  output [W-1:0] y;
  assign y = mixed;
endmodule

module top;
  wire [3:0] y;
  m u(4'b1100, y);
  initial begin
    #1;
    $display("%b", y);
  end
endmodule
