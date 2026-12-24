// The fill is zeros even when the integral value is signed and negative.
module t;
  bit signed [11:0] b;
  string s;
  initial begin
    b = -1;
    s = string'(b);
    $display("len=%0d", s.len());
    $display("%h %h", s[0], s[1]);
  end
endmodule
