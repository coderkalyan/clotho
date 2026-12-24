// 11.4.11, Table 11-20: with an ambiguous condition the arms are extended to one
// width and combined bit by bit. With a known condition nothing is combined.
module t;
  logic [15:0] a = 16'b0000_1111_xxxx_zzzz;
  logic [15:0] b = 16'b01xz_01xz_01xz_01xz;
  logic [3:0] c = 4'b01xz, d = 4'b01xz, e = 4'b0101;
  bit [2:0] m = 3'b011, n = 3'b101;
  logic        [3:0] u4 = 4'b1000;
  logic        [7:0] u8 = 8'b11111000;
  logic signed [3:0] s4 = 4'sb1000;
  logic signed [7:0] s8 = 8'sb11111000;
  logic one = 1'b1, cx = 1'bx, cz = 1'bz;
  logic [1:0] c0x = 2'b0x;
  initial begin
    $display("x:  %b", cx ? a : b);
    $display("z:  %b", cz ? a : b);
    $display("0x: %b", c0x ? a : b);
    $display("same arms: %b", cx ? c : d);
    $display("2-state arms: %b", cx ? m : n);
    $display("unsigned arms of 4 and 8 bits: %b", cx ? u4 : u8);
    $display("signed arms of 4 and 8 bits: %b", cx ? s4 : s8);
    $display("known condition: %b", one ? c : e);
  end
endmodule
