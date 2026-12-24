// 25.3: an interface may be declared inside an interface and instantiated there.
interface outer;
  interface inner;
    logic [7:0] v;
  endinterface
  inner x();
  inner y();
endinterface

module m(outer p);
  initial begin
    p.x.v = 8'h0a;
    p.y.v = 8'h0b;
  end
endmodule

module top;
  outer i();
  m u(.p(i));
  initial #1 $display("%h %h", i.x.v, i.y.v);
endmodule
