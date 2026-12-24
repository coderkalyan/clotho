// 4.9.3, 4.9.4, 10.6.2: a write with an intra-assignment delay is overridden if the
// variable is forced when the delay ends, although it was not when the statement ran.
module top;
  logic [3:0] f5 = 4'd1;
  logic [3:0] b5 = 4'd1;

  initial b5 = #5 4'd3;

  initial begin
    f5 <= #5 4'd3;
    #2 force f5 = 4'd9;
    force b5 = 4'd9;
    #5 $display("nonblocking #5, force at 2: %0d", f5);
    $display("blocking #5, force at 2: %0d", b5);
    release f5;
    release b5;
    #1 $display("both released: %0d %0d", f5, b5);
  end
endmodule
