// 20.11, 16.14.8: the success of an immediate assertion is nonvacuous, so NonvacuousOn after PassOff
// enables its pass action.
module top;
  bit v = 1;

  initial begin
    $assertpassoff;
    $assertnonvacuouson;
    a1: assert (v) $display("simple pass");
    a2: assert #0 (v) $display("deferred pass");
    #1 $display("done");
  end
endmodule
