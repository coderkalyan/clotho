// 20.9: only the least significant bit of a wider control bit is used.
// The vector has one 0, two 1s, four xs, eight zs.
module top;
  logic [14:0] v;
  int three;
  logic [3:0] w;
  initial begin
    v = 15'b0_11_xxxx_zzzzzzzz;
    three = 3;
    $display("2'b10 %0d", $countbits(v, 2'b10));
    $display("4'bzz0x %0d", $countbits(v, 4'bzz0x));
    $display("int 3 %0d", $countbits(v, three));
    w = 4'b010x;
    $display("variable 010x %0d", $countbits(v, w));
    w = 4'b001z;
    $display("variable 001z %0d", $countbits(v, w));
  end
endmodule
