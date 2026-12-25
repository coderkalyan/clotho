module top;
  logic signed [1:0][3:0] s;
  logic [1:0][3:0] u;
  int w;
  initial begin
    s = 8'hF0;
    u = 8'hF0;
    w = s;
    $display("signed %0d", w);
    w = u;
    $display("unsigned %0d", w);
    $display("%b", s < 0);
  end
endmodule
