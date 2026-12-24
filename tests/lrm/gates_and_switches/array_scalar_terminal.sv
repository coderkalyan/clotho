// 28.3.6: an expression as wide as the terminal itself connects to every instance.
module top;
  logic [3:0] in = 4'b1010;
  logic en;
  wire [3:0] out;
  bufif0 ar [3:0] (out, in, en);
  initial begin
    en = 1'b0;
    #1 $display("en=0 %b", out);
    en = 1'b1;
    #1 $display("en=1 %b", out);
  end
endmodule
