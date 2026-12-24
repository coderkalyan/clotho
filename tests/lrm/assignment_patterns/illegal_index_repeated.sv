// 10.9.1: the same index shall not be specified twice; the two keys differ in text only.
module top;
  int a [3];
  initial begin
    a = '{1:5, 2-1:6, default:0};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
