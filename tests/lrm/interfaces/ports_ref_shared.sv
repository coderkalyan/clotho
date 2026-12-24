// 25.4, 23.3.3.2: a ref port of an interface is the external variable itself.
interface share(ref int v);
endinterface

module m(share p);
  initial begin
    #1 p.v = 7;
    $display("%0d", top.x);
  end
endmodule

module top;
  int x;
  share i(.v(x));
  m u(.p(i));
endmodule
