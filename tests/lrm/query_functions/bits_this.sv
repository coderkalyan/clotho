// 20.6.2, 6.24.3: through this, local and protected properties are allowed and
// count.
class C;
  local int     a;
  protected int b;
  byte          c;
  function int width();
    return $bits(this);
  endfunction
endclass

module top;
  C c;
  initial begin
    c = new;
    $display("%0d", c.width());
  end
endmodule
