// 35.5.4, 35.5.6: class types cannot be passed to an import.
module t;
  class C;
    int x;
  endclass
  import "DPI-C" function void imp_a(input C c);
  initial $display("illegal");
endmodule
