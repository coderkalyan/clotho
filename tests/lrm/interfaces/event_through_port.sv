// 25.10: a named event of an interface is triggered and awaited through ports.
interface sig;
  event e;
endinterface

module source(sig p);
  initial #5 -> p.e;
endmodule

module sink(sig p);
  initial begin
    @(p.e);
    $display("event at %0d", $time);
  end
endmodule

module top;
  sig i();
  source a(.p(i));
  sink b(.p(i));
endmodule
