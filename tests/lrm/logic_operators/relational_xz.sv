// 11.4.4: any x or z bit in either operand makes the result 1'bx, even where
// the known bits already decide the relation.
module t;
  logic [3:0] a, b;
  initial begin
    a = 4'b1xxx; b = 4'b0001;
    $display("1xxx >  0001: %b", a > b);
    a = 4'b0001; b = 4'b1zzz;
    $display("0001 <  1zzz: %b", a < b);
    a = 4'b0x00; b = 4'b0000;
    $display("0x00 >= 0000: %b", a >= b);
    a = 4'b0000; b = 4'b00x0;
    $display("0000 <= 00x0: %b", a <= b);
  end
endmodule
