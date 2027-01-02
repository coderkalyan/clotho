// 23.3.3.7, 25.9: two inout ports connected to one net are that net through a handle, and an
// instance that connects the same ports apart keeps them apart.
interface pads(inout wire [3:0] p, inout wire [3:0] q);
  logic [3:0] dp = 'z, dq = 'z;
  assign p = dp;
  assign q = dq;
endinterface

module top;
  wire [3:0] m, n, o;
  pads same(m, m);
  pads split(n, o);
  virtual pads v;

  initial begin
    v = same;
    fork
      begin
        @(v.q);
        $display("q changed %h", v.q);
      end
    join_none
    #1 v.dp = 4'h1;
    #1 $display("%h %h %h", v.p, v.q, m);
    v = split;
    v.dp = 4'h2;
    v.dq = 4'h3;
    #1 $display("%h %h %h %h", v.p, v.q, n, o);
  end
endmodule
