// 11.4.1, 11.8.1: a part-select of the whole signed variable is still unsigned, so >>>= fills with 0.
module top;
  logic signed [7:0] s;
  initial begin
    s = 8'h80;
    s[7:0] >>>= 1;
    $display("s=%h", s);
  end
endmodule
