// 8.23: outside the class hierarchy, :: applies to static methods only.
class C;
  function void hello();
    $display("hello");
  endfunction
endclass

module t;
  initial C::hello();
endmodule
