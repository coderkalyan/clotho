// 25.3: an interface is never implicitly instantiated, at the top level or nested.
interface lone;
  initial $display("lone exists");
endinterface

module top;
  interface inner;
    initial $display("inner exists");
  endinterface
  initial $display("top only");
endmodule
