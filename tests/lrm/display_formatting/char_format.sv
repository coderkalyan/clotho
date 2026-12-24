// %c prints one character, the low byte of its argument, without padding for
// the width of the argument.
module top;
  logic [7:0]  a = 8'h41;
  logic [31:0] v = 101;
  logic [15:0] w = 16'h4142;
  initial begin
    $display("byte :%c:", a);
    $display("wide :%c:", v);
    $display("upper bits :%c:", w);
  end
endmodule
