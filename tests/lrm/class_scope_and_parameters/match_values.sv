// 8.25: parameter sets with the same values are one specialization, however the
// values are written. Each hit prints how often its specialization was hit.
class S #(int N = 1, int M = N + 1);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  localparam int L = 4;
  initial begin
    $display("4: %0d", S#(4)::hit());
    $display("2+2: %0d", S#(2 + 2)::hit());
    $display("named 4: %0d", S#(.N(4))::hit());
    $display("4,5: %0d", S#(4, 5)::hit());
    $display("reordered: %0d", S#(.M(5), .N(4))::hit());
    $display("localparam: %0d", S#(L)::hit());
    $display("sized: %0d", S#(8'd4)::hit());
    $display("4,6: %0d", S#(4, 6)::hit());
    $display("empty: %0d", S#()::hit());
    $display("1,2: %0d", S#(1, 2)::hit());
  end
endmodule
