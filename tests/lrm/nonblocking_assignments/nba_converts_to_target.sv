// 10.7, 10.8: a nonblocking assignment converts its value to the target's type as
// any assignment does.
module top;
  logic signed [7:0] wide;
  logic [3:0] narrow;
  int rounded;
  bit [3:0] two_state;

  initial begin
    wide <= 4'sb1000;
    narrow <= 8'ha5;
    rounded <= 2.6;
    two_state <= 4'bx1z0;
    #1;
    $display("sign-extended %b", wide);
    $display("truncated %h", narrow);
    $display("rounded %0d", rounded);
    $display("two-state %b", two_state);
  end
endmodule
