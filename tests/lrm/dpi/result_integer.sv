// 35.5.5: integer is a permitted argument type but not a permitted result type.
module t;
  import "DPI-C" function integer imp_a(input integer a);
  initial $display("illegal");
endmodule
