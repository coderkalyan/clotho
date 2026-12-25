module top;
  logic signed [3:0][3:0] s;
  int w;
  initial begin
    s = 16'hFFFF;
    w = s[2:1];
    $display("%0d", w);
    w = s[3:0];
    $display("%0d", w);
  end
endmodule
