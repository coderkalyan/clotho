// 18.13.2: the bounds are converted to int unsigned: a signed value is
// sign-extended, high bits are cut off, x becomes 0. Each range below then
// holds one value.
module top;
  logic signed [7:0] minus_one;

  initial begin
    minus_one = -1;
    $display("%h", $urandom_range(minus_one, 32'hFFFF_FFFF));
    $display("%0d", $urandom_range(64'h0000_0001_0000_0003, 3));
    $display("%0d", $urandom_range(4'b01x0, 4));
  end
endmodule
