// 3.13: the compilation-unit scope is one name space for its variables, functions and other items.
int a;
function void a(); endfunction

module top;
  initial $display("done");
endmodule
