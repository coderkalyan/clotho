// 11.5.1: the declaration determines the bit an address names; with [2:17]
// bit 2 is the most significant.
module t;
  logic [2:17] acc = 16'b1100_0000_0000_0010;
  int          i;
  initial begin
    i = 2;
    $display("acc[2] %b", acc[i]);
    i = 4;
    $display("acc[4] %b", acc[i]);
    i = 16;
    $display("acc[16] %b", acc[i]);
    i = 17;
    $display("acc[17] %b", acc[i]);
  end
endmodule
