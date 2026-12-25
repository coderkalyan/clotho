// 8.16, 8.25: two specializations of one class are different classes to $cast.
module t;
  class Base;
  endclass

  class Box #(type T = int) extends Base;
    function int width();
      return $bits(T);
    endfunction
  endclass

  initial begin
    Base b;
    Box #(int) wide;
    Box #(int) wide2;
    Box #(byte) narrow;
    int ok;

    wide = new;
    b = wide;
    ok = $cast(narrow, b);
    $display("other specialization: %0d null %0d", ok, narrow == null);
    ok = $cast(wide2, b);
    $display("same specialization: %0d width %0d", ok, wide2.width());
  end
endmodule
