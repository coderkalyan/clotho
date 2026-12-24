// 8.25 b), 6.20.2: an untyped parameter takes the type of its override, sign included,
// and equal values of nonmatching types give different specializations.
class U #(parameter P = 8'd0);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("8 bits: %0d", U#(8'd1)::hit());
    $display("4 bits: %0d", U#(4'd1)::hit());
    $display("real: %0d", U#(1.0)::hit());
    $display("8 bits signed: %0d", U#(8'sd1)::hit());
    $display("8 bits: %0d", U#(8'd1)::hit());
  end
endmodule
