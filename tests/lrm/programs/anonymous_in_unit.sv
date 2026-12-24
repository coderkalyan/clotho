// 24.6: a program can use the functions and classes that an anonymous program
// declares in the compilation unit.
program;
  function int f();
    return 5;
  endfunction
  class C;
    function int g();
      return f() + 1;
    endfunction
  endclass
endprogram

module top;
endmodule

program p;
  C c;
  initial begin
    c = new;
    $display("f=%0d g=%0d", f(), c.g());
  end
endprogram
