// 10.9.1: a replication shall represent an entire dimension; two elements do not fill three.
module top;
  int a [3];
  initial begin
    a = '{2{1}};
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
