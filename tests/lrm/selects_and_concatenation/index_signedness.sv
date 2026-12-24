// 11.5.1, 11.8.1: an address has the sign of its own expression, so the same
// three bits 110 name bit -2 when signed and bit 6 when unsigned.
module t;
  logic        [7:-8] v = 16'h0040;
  logic signed [2:0]  si = 3'b110;
  logic        [2:0]  ui = 3'b110;
  initial begin
    $display("signed %b", v[si]);
    $display("unsigned %b", v[ui]);
  end
endmodule
