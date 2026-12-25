// 8.25, 6.20.1: the default of a type parameter, and the type of a value parameter,
// can depend on an earlier type parameter and follow its override.
class G #(type T = int, type U = T, T init = 8'hFF);
  static function void show();
    $display("%0d %0d %0d", $bits(T), $bits(U), init);
  endfunction
endclass

module t;
  initial begin
    G#()::show();
    G#(byte)::show();
    G#(.U(shortint))::show();
    G#(byte, int)::show();
  end
endmodule
