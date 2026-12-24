// 3.12.1: a compilation-unit item may refer hierarchically into the design, from the top.
function int by_name();
  return top.u.v;
endfunction

function int by_root();
  return $root.top.u.v;
endfunction

module child;
  int v = 4;
endmodule

module top;
  child u();
  initial begin
    $display("by name %0d", by_name());
    $display("by $root %0d", by_root());
  end
endmodule
