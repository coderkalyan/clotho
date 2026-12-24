// 35.4: the linkage name of an export shall be a C identifier.
module t;
  function int \f+ (int a); return a; endfunction
  export "DPI-C" function \f+ ;
  initial $display("illegal");
endmodule
