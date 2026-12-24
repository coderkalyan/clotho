// 8.3: a class item may be a lone semicolon or carry an attribute, and the
// class and its constructor may repeat their names at the end.
class C;
  ;
  (* keep *) int x = 2;
  function new();
    x = x + 1;
  endfunction : new
  ;
endclass : C

module top;
  C c;
  initial begin
    c = new;
    $display("x %0d", c.x);
  end
endmodule
