// 5.11: nested replications each fill one dimension; the inner braces of a replication are removed.
module top;
  int n [1:2][1:6] = '{2{'{3{4, 5}}}};
  initial begin
    $display("%0d %0d %0d %0d %0d %0d", n[1][1], n[1][2], n[1][3], n[1][4], n[1][5], n[1][6]);
    $display("%0d %0d %0d %0d %0d %0d", n[2][1], n[2][2], n[2][3], n[2][4], n[2][5], n[2][6]);
  end
endmodule
