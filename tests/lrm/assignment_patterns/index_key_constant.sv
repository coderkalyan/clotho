// 10.9, Syntax 10-5: an array key is any constant expression, so a parameter names an index.
module top;
  localparam int P = 1;
  int a [4];
  initial begin
    a = '{P:5, P+1:6, default:0};
    $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
