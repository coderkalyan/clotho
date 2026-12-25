// 35.2.1: an import can occur only where a subroutine definition can, not in a block.
module t;
  initial begin
    import "DPI-C" function void imp_a();
    $display("illegal");
  end
endmodule
