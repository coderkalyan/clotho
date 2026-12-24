// 8.25 b): all the bits of a value count, however wide it is.
class S #(logic [99:0] P = 100'd0);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("bit 80 clear %0d", S#(100'd5)::hit());
    $display("bit 80 set %0d", S#(100'd5 | (100'd1 << 80))::hit());
    $display("bit 80 set %0d", S#(100'd5 | (100'd1 << 80))::hit());
  end
endmodule
