// 11.4.12: the size is the sum of the operand sizes with no limit at a
// machine word. Operands may straddle one, be wider than one and hold x or z,
// and there may be more of them than a word has bits.
module t;
  logic [39:0] a = 40'h0123456789;
  logic [39:0] b = 40'hABCDEF0246;
  logic [39:0] c = 40'h13579BDF02;
  bit   [3:0]  d = 4'ha;
  logic [71:0] e = 72'h10xz23456789abcdef;
  logic [3:0]  f = 4'h5;
  logic [65:0] v = 66'h1_0000_0000_0000_000b;
  logic [65:0] r;
  initial begin
    $display("straddling %h", {a, b, c});
    $display("wide operand %h", {d, e, f});
    r = {v[0],  v[1],  v[2],  v[3],  v[4],  v[5],  v[6],  v[7],  v[8],  v[9],  v[10],
         v[11], v[12], v[13], v[14], v[15], v[16], v[17], v[18], v[19], v[20], v[21],
         v[22], v[23], v[24], v[25], v[26], v[27], v[28], v[29], v[30], v[31], v[32],
         v[33], v[34], v[35], v[36], v[37], v[38], v[39], v[40], v[41], v[42], v[43],
         v[44], v[45], v[46], v[47], v[48], v[49], v[50], v[51], v[52], v[53], v[54],
         v[55], v[56], v[57], v[58], v[59], v[60], v[61], v[62], v[63], v[64], v[65]};
    $display("66 operands %h", r);
  end
endmodule
