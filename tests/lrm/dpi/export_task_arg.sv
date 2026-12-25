// 35.8, 35.5.6: the restrictions on exported functions hold for exported tasks.
module t;
  task f(input int d []); endtask export "DPI-C" task f;
  initial $display("illegal");
endmodule
