// A wait condition that reads one member through two handles is evaluated again
// when either instance changes, whichever comes last.
interface bus;
  logic a = 0;
  logic b = 0;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus w = i0, v = i1;

  initial wait (w.a && v.a) $display("second handle last %0d", $time);
  initial wait (w.b && v.b) $display("first handle last %0d", $time);

  initial begin
    #1 i0.a = 1;
    #1 i1.a = 1;
    #1 i1.b = 1;
    #1 i0.b = 1;
  end
endmodule
