// 13.4.3: system task calls are ignored in a constant function call, but not when
// the same function is called in simulation.
module top;
  function int f();
    $display("called");
    return 3;
  endfunction

  localparam int P = f();

  initial begin
    $display("P=%0d", P);
    void'(f());
  end
endmodule
