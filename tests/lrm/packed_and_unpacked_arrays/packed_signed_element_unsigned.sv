module top;
  logic signed [1:0][3:0] s;
  int w;
  initial begin
    s = 8'hFF;
    w = s[1];
    $display("%0d", w);
    $display("%b", s[1] < 0);
  end
endmodule
