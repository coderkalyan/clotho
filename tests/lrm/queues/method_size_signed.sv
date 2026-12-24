// 7.10.2.1: size() returns int, a signed type, so arithmetic on the size of an
// empty queue can go below 0.
module top;
  int q[$];

  initial begin
    $display("size minus 1 is %0d", q.size() - 1);
    $display("negative %0d", (q.size() - 1) < 0);
    $display("above -1 %0d", q.size() > -1);
  end
endmodule
