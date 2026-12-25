// 5.7.1: the base letter, the s designator, the digits a to f, x and z are
// case insensitive.
module t;
  initial begin
    $display("D %h", 8'D165);
    $display("H %h", 8'HA5);
    $display("O %h", 8'O245);
    $display("B %h", 8'B10100101);
    $display("mixed digits %h", 16'haBcD);
    $display("S %0d", 8'Shff);
    $display("SH %0d", 8'SHFF);
    $display("X and Z %b", 4'bXZ01);
  end
endmodule
