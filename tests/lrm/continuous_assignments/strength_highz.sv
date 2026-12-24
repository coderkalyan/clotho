// highz1 turns a driven 1 into z, and highz0 a driven 0.
module top;
  logic a;
  wire (highz1, strong0) h1 = a;
  wire (pull1, highz0) h0 = a;
  initial begin
    a = 1;
    #1 $display("h1=%b %v h0=%b %v", h1, h1, h0, h0);
    a = 0;
    #1 $display("h1=%b %v h0=%b %v", h1, h1, h0, h0);
  end
endmodule
