// $finish in a function called by a final procedure ends the simulation at once:
// neither the function nor its caller continues.
module top;
  initial #5 $finish;

  function void stop();
    $display("in function");
    $finish;
    $display("function continued");
  endfunction

  final begin
    stop();
    $display("caller continued");
  end
endmodule
