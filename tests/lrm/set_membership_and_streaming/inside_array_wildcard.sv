// 11.4.13: x and z are do-not-cares in array elements too.
module top;
  logic [3:0] members [2];
  logic [3:0] a;
  initial begin
    members[0] = 4'b0000;
    members[1] = 4'b1x0z;
    a = 4'b1101;
    $display("%b %b", a, a inside {members});
    a = 4'b1111;
    $display("%b %b", a, a inside {members});
  end
endmodule
