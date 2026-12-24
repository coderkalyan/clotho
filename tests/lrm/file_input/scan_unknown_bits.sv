// 21.3.4.3: an x bit anywhere in the source of $sscanf makes it return -1, even
// after the text that the format reads.
module top;
  integer code, n;
  logic [23:0] src;
  initial begin
    src = "12 ";
    src[0] = 1'bx;
    code = $sscanf(src, "%d", n);
    $display("%0d", code);
  end
endmodule
