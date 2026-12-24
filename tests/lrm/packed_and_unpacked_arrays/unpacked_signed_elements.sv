module top;
  logic signed [3:0] s [2];
  logic [3:0] u [2];
  int w;
  initial begin
    s[1] = 4'hF;
    u[1] = 4'hF;
    w = s[1];
    $display("%0d", w);
    w = u[1];
    $display("%0d", w);
    $display("%b", s[1] < 0);
  end
endmodule
