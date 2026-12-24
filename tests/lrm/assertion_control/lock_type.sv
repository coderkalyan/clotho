// 20.11: Lock applies to the specified assertion types only.
module top;
  bit v = 1;

  initial begin
    $assertcontrol(1, 2);
    $assertcontrol(4);
    a1: assert (v) $display("simple");
    a2: assert #0 (v) $display("deferred");
    #1 $display("done");
  end
endmodule
