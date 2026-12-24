// 5.11: the nesting of braces follows the dimensions; a replication may fill one of them.
module top;
  int n [1:2][1:3] = '{'{0, 1, 2}, '{3{4}}};
  initial begin
    $display("%0d %0d %0d", n[1][1], n[1][2], n[1][3]);
    $display("%0d %0d %0d", n[2][1], n[2][2], n[2][3]);
  end
endmodule
