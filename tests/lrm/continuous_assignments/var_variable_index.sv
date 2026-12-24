// The longest static prefix of m[1][i] is m[1], so it does not overlap m[0].
module top;
  logic [3:0] a;
  logic [3:0] m [2];
  int i;
  assign m[0] = a;
  initial begin
    a = 4'd5;
    i = 2;
    m[1][i] = 1'b1;
    #1 $display("m[0]=%b m[1]=%b", m[0], m[1]);
  end
endmodule
