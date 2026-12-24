// 21.3.4.3, 5.9: %s fills a 128-bit variable with 16 characters, and %d stores a negative
// number that needs more than 64 bits. The number is -(2**64 + 1), which in 96 bits is
// -2 in the upper 32 and all ones below.
module top;
  integer code;
  logic [127:0] text;
  logic signed [95:0] number;
  initial begin
    code = $sscanf("HelloWideWorld!!", "%s", text);
    $display("%0d %h", code, text);
    code = $sscanf("-18446744073709551617", "%d", number);
    $display("%0d %h", code, number);
  end
endmodule
