// 28.11: a value whose strength is highz leaves the net at z.
module top;
  logic d;
  wire (strong1, highz0) up = d;
  wire (highz1, strong0) down = d;
  initial begin
    d = 1'b1;
    #1 $display("1: %b %b", up, down);
    d = 1'b0;
    #1 $display("0: %b %b", up, down);
  end
endmodule
