// 11.3.6, 6.12: a shortreal target rounds to single precision, in the value and in the variable.
module top;
  shortreal sr;
  initial begin
    $display("value 0.5 %0d", (sr = 0.5) == 0.5);
    $display("value 0.1 %0d", (sr = 0.1) == 0.1);
    sr = 0.0;
    sr += 0.1;
    $display("compound 0.1 %0d", sr == 0.1);
  end
endmodule
