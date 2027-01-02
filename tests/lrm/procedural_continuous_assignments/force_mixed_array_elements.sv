// 6.21, 10.6.2: each element of an unpacked array is a singular variable, judged alone.
module top;
  logic [7:0] m [2];
  logic [7:0] a = 8'h03;
  assign m[0] = a;
  initial m[1] = 8'h10;
  initial begin
    #10 force m[0] = 8'hff;
    force m[1] = 8'hff;
    #1 $display("%h %h", m[0], m[1]);
    a = 8'h05;
    #1 release m[0];
    release m[1];
    #1 $display("%h %h", m[0], m[1]);
    m[1] = 8'h20;
    $display("%h %h", m[0], m[1]);
  end
endmodule
