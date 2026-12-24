// 26.2: a package may refer hierarchically to an identifier created within it.
package p;
  function void tick();
    static int calls = 0;
    calls++;
  endfunction
  function int made();
    return tick.calls;
  endfunction
endpackage

module top;
  initial begin
    repeat (3) p::tick();
    $display("calls %0d", p::made());
  end
endmodule
