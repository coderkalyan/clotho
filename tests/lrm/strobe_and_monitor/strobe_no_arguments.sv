// $strobe without arguments prints a newline, as $display does, at the end of the step.
module top;
  initial begin
    $strobe;
    $display("same step");
    #10 $display("next step");
    #10 $finish;
  end
endmodule
