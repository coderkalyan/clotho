// 23.3.3.3, 25.9: an inout port is the net connected to it in that instance, and an
// unconnected one is a net of the instance itself. A handle reads that net, and drives it
// through a variable and a continuous assignment of the interface.
interface pad(inout wire [3:0] p);
  logic [3:0] d = 'z;
  assign p = d;
  function logic [3:0] get();
    return p;
  endfunction
endinterface

module wrap(inout wire [3:0] x);
  pad u(x);
endmodule

module top;
  logic [3:0] rc = 4'h6;
  wire [3:0] a, b, c;
  assign a = 4'h3;
  assign b = 4'h9;
  assign c = rc;
  pad open0();
  pad i0(a);
  pad i1(b);
  pad open1();
  wrap w(c);
  virtual pad v;
  virtual pad h[5];

  initial begin
    h = '{open0, i0, i1, open1, w.u};
    #1;
    foreach (h[k]) begin
      v = h[k];
      $display("%0d %h %h", k, v.p, v.get());
    end
    v = open1;
    v.d = 4'h5;
    #1 $display("drive open %h %h %h", v.p, open1.p, open0.p);
    v.d = 'z;
    v = w.u;
    rc = 'z;
    v.d = 4'h7;
    #1 $display("drive two levels %h %h %h %h", v.p, c, a, b);
  end
endmodule
