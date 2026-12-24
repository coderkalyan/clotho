// 24.6: a function of the compilation unit is outside any program, and shall not
// call a function of an anonymous program.
program;
  function int f();
    return 5;
  endfunction
endprogram

function int outside();
  return f();
endfunction

module top;
endmodule
