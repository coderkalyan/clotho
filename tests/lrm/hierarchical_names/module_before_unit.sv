// 23.8.1: the module is searched to its end before the compilation unit.
function void who();
  $display("unit");
endfunction

module top;
  initial #1 who();
  function void who();
    $display("module");
  endfunction
endmodule
