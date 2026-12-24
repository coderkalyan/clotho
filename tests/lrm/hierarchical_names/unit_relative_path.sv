// 3.12.1: a path in the compilation unit starts at the top of the design, not at the caller.
function void set();
  u.v = 3;
endfunction

module leaf;
  int v;
endmodule

module top;
  leaf u();
  initial begin
    set();
    $display("done");
  end
endmodule
