// An integer format cannot take an unpacked aggregate, not even the array of
// byte that %s accepts.
module top;
  byte a [2] = '{104, 105};
  initial begin
    $display("%h", a);
  end
endmodule
