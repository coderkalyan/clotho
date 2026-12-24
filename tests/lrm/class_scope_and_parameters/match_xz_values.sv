// 8.25 b): x, z and 0 are different values, and x is the same value as x.
class S #(logic [1:0] P = 2'b00);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("0x: %0d", S#(2'b0x)::hit());
    $display("0z: %0d", S#(2'b0z)::hit());
    $display("00: %0d", S#(2'b00)::hit());
    $display("0x: %0d", S#(2'b0x)::hit());
    $display("0z: %0d", S#(2'b0z)::hit());
  end
endmodule
