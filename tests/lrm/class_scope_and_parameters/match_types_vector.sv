// 8.25 a), 6.22.1 e): a vector type matches the predefined type of the same width, sign
// and number of states, so both give one specialization.
class S #(type T = int);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("int: %0d", S#(int)::hit());
    $display("bit signed [31:0]: %0d", S#(bit signed [31:0])::hit());
  end
endmodule
