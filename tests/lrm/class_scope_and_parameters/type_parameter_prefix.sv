// 8.23: a type parameter that resolves to a class can prefix ::.
class Red;
  static int n = 1;
  localparam int K = 10;
  static function string name();
    return "red";
  endfunction
endclass

class Blue;
  static int n = 2;
  localparam int K = 20;
  static function string name();
    return "blue";
  endfunction
endclass

class Reader #(type T = Red);
  static function void show();
    $display("%s %0d %0d", T::name(), T::n, T::K);
    T::n = T::n + 100;
  endfunction
endclass

module t;
  initial begin
    Reader#()::show();
    Reader#(Blue)::show();
    Reader#(Blue)::show();
    $display("after %0d %0d", Red::n, Blue::n);
  end
endmodule
