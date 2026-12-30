// 18.12, 6.20.6: a constant cannot be written, so it is no argument.
module top;
  const int c = 1;
  int ok;
  initial begin
    ok = std::randomize(c);
    $display("ok=%0d", ok);
  end
endmodule
