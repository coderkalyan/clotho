// 20.8.2: the functions take and return real, so a shortreal argument does not
// make the computation single precision.
module top;
  shortreal s;
  initial begin
    s = 2.0;
    $display("sqrt %0.9f", $sqrt(s));
  end
endmodule
