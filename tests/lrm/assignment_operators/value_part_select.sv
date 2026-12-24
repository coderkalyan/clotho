// 11.3.6, 11.8.1: the left-hand side is a part-select, which is unsigned even in a signed variable.
module top;
  logic signed [7:0] s;
  int y;
  initial begin
    s = 0;
    y = (s[3:0] = 4'hf);
    $display("y=%0d s=%h", y, s);
  end
endmodule
