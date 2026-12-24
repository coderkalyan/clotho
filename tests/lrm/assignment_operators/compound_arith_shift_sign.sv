// 11.4.1, 11.4.10: the target alone decides whether >>>= fills with the sign.
module top;
  logic signed [7:0] s;
  logic [7:0] u;
  logic [2:0] ucount;
  logic signed [2:0] scount;
  initial begin
    ucount = 2;
    scount = 2;
    s = 8'hf0;
    s >>>= ucount;
    $display("s=%h", s);
    u = 8'hf0;
    u >>>= scount;
    $display("u=%h", u);
  end
endmodule
