// 8.3: a class has no import declarations among its items.
module t;
  class C;
    import "DPI-C" function void imp_a();
  endclass
  initial $display("illegal");
endmodule
