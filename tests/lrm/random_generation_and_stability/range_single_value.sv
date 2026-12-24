// 18.13.2: a range whose bounds are equal holds one value.
module top;
  initial begin
    $display("%0d", $urandom_range(5, 5));
    $display("%0d", $urandom_range(0));
    $display("%h", $urandom_range(32'hFFFF_FFFF, 32'hFFFF_FFFF));
  end
endmodule
