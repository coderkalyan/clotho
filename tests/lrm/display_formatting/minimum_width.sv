// A field width of 0 drops leading spaces and zeros in every radix, but the
// value zero still prints one digit.
module top;
  logic [11:0] v = 12'h00a;
  logic [11:0] zero = 12'h000;
  initial begin
    $display(":%0d:%0h:%0o:%0b:", v, v, v, v);
    $display(":%0d:%0h:%0o:%0b:", zero, zero, zero, zero);
  end
endmodule
