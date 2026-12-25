// 35.5.5, 35.5.6: shortreal is passed and returned as a C float.
module t;
  import "DPI-C" function shortreal sqrtf(input shortreal x);
  initial $display("root %0.2f", sqrtf(2.25));
endmodule
