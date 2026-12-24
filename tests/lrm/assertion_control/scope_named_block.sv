// 20.11: any scope can be named, here a named block in procedural code.
module top;
  bit v = 1;

  initial begin : main
    $assertoff(0, top.main.inner);
    begin : inner
      a1: assert (v) $display("inner");
    end
    a2: assert (v) $display("outer");
  end
endmodule
