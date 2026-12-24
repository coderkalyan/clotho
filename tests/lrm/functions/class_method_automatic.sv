// 13.4.2, 6.21: a class method is automatic, though the module around the class
// is static.
module top;
  class C;
    function int count();
      int n;
      n++;
      return n;
    endfunction
  endclass

  C c;

  initial begin
    c = new();
    repeat (2) $display("%0d", c.count());
  end
endmodule
