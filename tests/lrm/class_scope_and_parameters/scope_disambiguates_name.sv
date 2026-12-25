// 8.23: a class-scoped name is the class member, a plain name is the local one.
class Base;
  typedef enum {bin, oct, dec, hex} radix;
  static function int pick(radix r, int n);
    return r * 1000 + n;
  endfunction
endclass

module t;
  int hex = 123;
  initial begin
    $display("plain %0d", hex);
    $display("scoped %0d", Base::hex);
    $display("both %0d", Base::pick(Base::hex, hex));
  end
endmodule
