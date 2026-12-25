// 10.9.1: an index key can be a negative declared index.
module top;
  int a [-1:1];
  initial begin
    a = '{-1:4, default:0};
    $display("a[-1]=%0d a[0]=%0d a[1]=%0d", a[-1], a[0], a[1]);
  end
endmodule
