// 35.7: the exported function shall be defined in the scope of the export.
module t;
  export "DPI-C" function nowhere;
  initial $display("illegal");
endmodule
