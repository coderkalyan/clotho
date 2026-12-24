// 11.4.14, A.6.1: a stream of variables may be the target of a continuous assignment.
module top;
  logic [15:0] src = 16'h1234;
  logic [7:0] x, y;
  assign {>>{x, y}} = src;
  initial begin
    #1 $display("%h %h", x, y);
    src = 16'h5678;
    #1 $display("%h %h", x, y);
  end
endmodule
