// 10.8: a class parameter with an explicit type converts its default and the
// value given on the left of ::.
module top;
  class Holder #(parameter int P = 2.5);
    static function int get();
      return P;
    endfunction
  endclass
  initial begin
    $display("default %0d", Holder#()::get());
    $display("override %0d", Holder#(3.5)::get());
  end
endmodule
