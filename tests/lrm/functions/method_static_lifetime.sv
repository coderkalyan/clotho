// 8.6: a class method shall not be declared with a static lifetime.
class C;
  function static int f(); return 1; endfunction
endclass

module top;
  initial $display("done");
endmodule
