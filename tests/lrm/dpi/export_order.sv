// 35.7: an export and the definition of its function can occur in any order.
module t;
  export "DPI-C" function early;
  function int early(int a); return a + 1; endfunction
  function int late(int a); return a + 2; endfunction
  export "DPI-C" function late;
  initial $display("early=%0d late=%0d", early(10), late(10));
endmodule
