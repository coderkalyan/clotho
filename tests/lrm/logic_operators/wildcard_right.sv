// 11.4.6: x and z bits of the right operand match any bit of the left one,
// including x and z.
module t;
  logic [3:0] l, r;
  initial begin
    l = 4'b1010; r = 4'b1x1z;
    $display("1010 1x1z: ==? %b !=? %b", l ==? r, l !=? r);
    l = 4'b1010; r = 4'b0x1z;
    $display("1010 0x1z: ==? %b !=? %b", l ==? r, l !=? r);
    l = 4'bxz10; r = 4'bzx10;
    $display("xz10 zx10: ==? %b !=? %b", l ==? r, l !=? r);
  end
endmodule
