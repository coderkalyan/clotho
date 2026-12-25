// 35.2.1, 35.4, 35.7, 23.3.1: two top-level modules export under one linkage name, and
// both call an export of the compilation-unit scope, whose state exists once.
import "DPI-C" function void imp_unit(input int a);
export "DPI-C" function next_id;
int calls;
function int next_id();
  calls = calls + 1;
  return calls;
endfunction

module ta;
  int base = 10;
  export "DPI-C" function id;
  function int id(); return base + next_id(); endfunction
  initial #1 $display("ta %0d", id());
endmodule

module tb;
  int base = 20;
  export "DPI-C" function id;
  function int id(); return base + next_id(); endfunction
  initial #2 $display("tb %0d", id());
endmodule
