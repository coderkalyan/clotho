module top;
  logic [7:0] x;
  logic [7:0] b [2];
  logic [7:0] a [0:2];
  assign a = {x, b};
  initial begin
    x = 8'h01;
    b = '{8'h02, 8'h03};
    #1 $display("%h %h %h", a[0], a[1], a[2]);
    b[1] = 8'h04;
    #1 $display("%h %h %h", a[0], a[1], a[2]);
    x = 8'h05;
    #1 $display("%h %h %h", a[0], a[1], a[2]);
    $finish;
  end
endmodule
