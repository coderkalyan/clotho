// 11.2.1: every operator can be used in a constant expression and follows the same
// x, sign and merge rules there.
module t;
  localparam logic EQ = 4'b1x00 == 4'b0000;
  localparam logic LT = 4'b0001 < 4'b1xxx;
  localparam logic CASE_EQ = 4'b01xz === 4'b01xz;
  localparam logic WILD = 4'b1010 ==? 4'b1x1z;
  localparam logic AND = 1'bx && 1'b0;
  localparam logic IMP = 1'b0 -> 1'b0;
  localparam logic EQV = 2'b10 <-> 2'b01;
  localparam logic RED = ~&4'b11x1;
  localparam logic [7:0] ASR = 8'sh90 >>> 2;
  localparam logic [3:0] SHX = 4'b0000 << 1'bx;
  localparam logic [3:0] MERGE = 1'bx ? 4'b0011 : 4'b0101;
  initial begin
    $display("1x00 == 0000: %b", EQ);
    $display("0001 < 1xxx: %b", LT);
    $display("01xz === 01xz: %b", CASE_EQ);
    $display("1010 ==? 1x1z: %b", WILD);
    $display("x && 0: %b", AND);
    $display("0 -> 0: %b", IMP);
    $display("10 <-> 01: %b", EQV);
    $display("~&11x1: %b", RED);
    $display("signed 90 >>> 2: %h", ASR);
    $display("0000 << x: %b", SHX);
    $display("x ? 0011 : 0101: %b", MERGE);
  end
endmodule
