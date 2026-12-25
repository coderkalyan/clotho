// 35.5.4: signatures shall agree regardless of scope, and for implicit linkage names.
import "DPI-C" function int calc(input int a);

module t;
  import "DPI-C" calc = function int other(input real a);
  initial $display("illegal");
endmodule
