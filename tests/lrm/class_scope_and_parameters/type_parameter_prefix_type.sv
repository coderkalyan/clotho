// 6.20.3, 8.23: a type can be selected through a type parameter by a typedef, a type
// parameter assignment and the type operator.
class Src;
  typedef byte elem_t;
endclass

class Wide;
  typedef shortint elem_t;
endclass

class G #(type T = Src);
  typedef T::elem_t a_t;
  localparam type b_t = T::elem_t;
  a_t a;
  b_t b;
  var type(T::elem_t) c;
  function void show();
    $display("typedef %0d", $bits(a));
    $display("parameter %0d", $bits(b));
    $display("type operator %0d", $bits(c));
  endfunction
endclass

module t;
  G#() x = new;
  G#(Wide) y = new;
  initial begin
    x.show();
    y.show();
  end
endmodule
