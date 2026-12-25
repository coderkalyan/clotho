// 20.6.2, 6.24.3: a handle with local members is not allowed, except this.
class C;
  local int a;
  byte      b;
endclass

module top;
  C c;
  initial begin
    c = new;
    $display("%0d", $bits(c));
  end
endmodule
