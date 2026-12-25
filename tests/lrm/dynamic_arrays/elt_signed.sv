// 7.4.6: signedness given in the declaration of an unpacked array applies to its elements.
module test;
  logic signed [3:0] s[];
  logic [3:0] u[];
  int y;
  initial begin
    s = new[1];
    u = new[1];
    s[0] = 4'b1110;
    u[0] = 4'b1110;
    y = s[0];
    $display("%0d", y);
    y = u[0];
    $display("%0d", y);
  end
endmodule
