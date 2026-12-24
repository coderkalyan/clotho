// 11.4.10: a shift by the width of the operand or more vacates every bit; no high
// bit of the count is ignored.
module t;
  logic [7:0] ones = 8'hFF;
  logic signed [7:0] s80 = 8'sh80;
  logic [31:0] w32 = 32'hFFFFFFFF;
  logic [63:0] w64 = 64'hFFFFFFFFFFFFFFFF;
  logic [6:0] c8 = 7'd8, c32 = 7'd32, c64 = 7'd64;
  logic [63:0] huge_count = 64'h0000000100000000;
  initial begin
    $display("8 bits << 8: %h", ones << c8);
    $display("signed 8 bits >>> 8: %h", s80 >>> c8);
    $display("32 bits << 32: %h", w32 << c32);
    $display("32 bits >> 32: %h", w32 >> c32);
    $display("64 bits << 64: %h", w64 << c64);
    $display("64 bits >> 64: %h", w64 >> c64);
    $display("8 bits >> 2**32: %h", ones >> huge_count);
    $display("signed 8 bits >>> 2**32: %h", s80 >>> huge_count);
  end
endmodule
