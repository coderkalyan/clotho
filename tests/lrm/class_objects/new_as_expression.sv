// 8.8, A.8.4: new is part of an assignment or a declaration, not an expression
// that can be an argument.
class C;
  int x = 1;
endclass

module top;
  function automatic void show(C c);
    $display("%0d", c.x);
  endfunction
  initial begin
    show(new);
  end
endmodule
