// 24.6: an anonymous program's items share the name space of the compilation
// unit, so the unit shall not declare another item of the same name.
program;
  function int f();
    return 5;
  endfunction
endprogram

int f;

module top;
endmodule
