// 28.11: a value whose strength is highz leaves the net at high impedance.
module top;
  logic d;
  wire (strong1, highz0) up = d;
  wire (highz1, strong0) down = d;
  wire bus;
  assign (highz1, strong0) bus = d;
  assign (weak1, weak0) bus = 1'b1;
  initial begin
    d = 1'b1;
    #1 $display("1: %v %v %v", up, down, bus);
    d = 1'b0;
    #1 $display("0: %v %v %v", up, down, bus);
  end
endmodule
