// 8.25, 23.10: an override is converted to the type of the parameter, and it is the
// converted value that identifies the specialization.
class S #(bit [3:0] N = 0);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("4: %0d", S#(4)::hit());
    $display("20: %0d", S#(20)::hit());
    $display("value %0d", S#(20)::N);
  end
endmodule
