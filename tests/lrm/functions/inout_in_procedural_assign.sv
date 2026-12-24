// 13.4: a function with an inout argument shall not be called in a procedural
// continuous assignment.
module top;
  int v;
  int x;

  function int f(inout int a);
    return a;
  endfunction

  initial begin
    $display("start");
    assign x = f(v);
  end
endmodule
