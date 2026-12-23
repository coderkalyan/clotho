// 13.4.2, 8.10: the static of a static method is not a lifetime: its variables
// are automatic.
class C;
  static function int count();
    int n;
    n++;
    return n;
  endfunction
endclass

module top;
  initial repeat (2) $display("%0d", C::count());
endmodule
