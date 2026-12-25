// The legal counterpart of raw_two_value_array: an element is packed. The
// bytes of the word read the same in either byte order.
module top;
  logic [31:0] a [2] = '{32'h41424241, 32'h43444443};
  initial begin
    $display("%u", a[1]);
  end
endmodule
